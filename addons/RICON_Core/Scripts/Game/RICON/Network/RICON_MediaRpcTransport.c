class RICON_GameMediaPacketItems
{
	ref RICON_MediaEgressRoute m_Route;
	ref array<ref RICON_MediaEgressItem> m_Items = {};
}

//! Optional direct egress for items admitted by the synchronous fanout.
class RICON_MediaRpcTransport : RICON_MediaFanoutTransport
{
	protected ref RICON_GameControllerLifecycle m_Bridge;
	protected ref RICON_LifecycleStateMachine m_Lifecycle;
	protected ref RICON_MediaWirePublication m_Publication;
	protected RICON_MediaEgressRoute m_RevokeRoute;
	protected int m_iRevokeSeq;
	protected bool m_bClosed;
	protected string m_sRfTimebaseId;
	protected bool m_bHistoricalRf;
	protected RICON_MediaEgressItem m_SendingRfV3Item;
	protected ref map<int, ref RICON_GameMediaPacketItems> m_GameMediaPackets;
	protected RICON_GameMediaPacketItems m_ReadyGameMediaPacket;
	protected RICON_GameMediaPacketItems m_SendingGameMediaPacket;
	protected RICON_MediaFanout m_GameMediaFanout;
	protected int m_iGameMediaTick;
	protected int m_iGameMediaSentFrames, m_iGameMediaSentPackets;

	bool Configure(RICON_GameControllerLifecycle bridge, RICON_LifecycleStateMachine lifecycle,
		int maxRoutes = 64, int ackTimeoutMs = 500, int maxUsedPolicies = 4096, string rfTimebaseId = "", bool historicalRf = false)
	{
		if (m_bClosed || m_Bridge || !bridge || !bridge.MatchesLifecycle(lifecycle)) return false;
		if (historicalRf && rfTimebaseId.IsEmpty()) return false;
		if (!rfTimebaseId.IsEmpty() && !RICON_TemporalSnapshots.ValidKey(rfTimebaseId)) return false;
		RplMode mode = RplSession.Mode();
		if (mode != RplMode.Dedicated && mode != RplMode.Listen) return false;
		RICON_MediaWirePublication publication = new RICON_MediaWirePublication();
		if (!publication.Configure(lifecycle.GetSessionEpoch(), maxRoutes, ackTimeoutMs, maxUsedPolicies)) return false;
		m_Publication = publication;
		m_Bridge = bridge;
		m_Lifecycle = lifecycle;
		m_sRfTimebaseId = rfTimebaseId;
		m_bHistoricalRf = historicalRf;
		return true;
	}

	string GetRfTimebaseId() { return m_sRfTimebaseId; }
	int GetWireVersion()
	{
		if (m_bHistoricalRf) return 3;
		if (m_sRfTimebaseId.IsEmpty()) return 1;
		return 2;
	}

	override bool PrepareBranch(RICON_MediaFanout fanout, RICON_MediaEgressItem item, int nowMs)
	{
		bool confirmedWithoutInstall;
		return PrepareWireHead(fanout, item, nowMs, confirmedWithoutInstall);
	}

	bool PrepareWireHead(RICON_MediaFanout fanout, RICON_MediaEgressItem item, int nowMs, out bool confirmedWithoutInstall)
	{
		confirmedWithoutInstall = false;
		if (!IsCurrent() || !fanout || !item || !item.m_Route || !item.m_Block || nowMs >= item.m_iDeadlineMs) return false;
		RICON_MediaEgressRoute route = item.m_Route;
		RICON_QueuedMediaBlock block = item.m_Block;
		if (!m_bHistoricalRf && (block.m_RfHistory || block.m_CaptureEnvelope)) return false;
		if (item.m_iPayloadBytes < 1 || item.m_iPayloadBytes > RICON_MediaWireV1.MAX_PAYLOAD_BYTES
			|| block.m_iSampleCount < 1 || block.m_iSampleCount > RICON_MediaWireV1.MAX_SAMPLE_COUNT
			|| block.m_iFirstSampleIndex < 0 || block.m_iFirstSampleIndex > int.MAX - block.m_iSampleCount) return false;
		if (m_bHistoricalRf)
		{
			if (!RICON_MediaWireRfV3.Matches(item, m_sRfTimebaseId)) return false;
		}
		else if (!m_sRfTimebaseId.IsEmpty() && !RICON_MediaWireRfV2.Matches(item, block.m_RfBudget, m_sRfTimebaseId)) return false;
		if (!route.m_Source.Same(block.m_Binding)) return false;
		// The fanout has already checked this exact head. A confirmed install still uses the live authority clock.
		if (m_bHistoricalRf && fanout.IsPreparingWireHead(item, m_Bridge, m_Lifecycle))
		{
			int authorityNowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
			if (authorityNowMs < nowMs || authorityNowMs >= item.m_iDeadlineMs) return false;
			if (m_Publication.CanSend(route, block.m_iSequence, block.m_iFirstSampleIndex, authorityNowMs))
			{
				confirmedWithoutInstall = true;
				return true;
			}
		}
		return PrepareRouteInstall(fanout, route, block.m_iSequence, block.m_iFirstSampleIndex, item.m_iDeadlineMs, nowMs);
	}

	bool PrimeGameVoiceRoute(RICON_MediaFanout fanout, RICON_MediaEgressRoute route,
		int firstSequence, int firstSampleIndex, int deadlineMs, int nowMs)
	{
		if (GetWireVersion() != 3 || m_sRfTimebaseId != "game-open-rf" || !IsCurrent()
			|| nowMs >= deadlineMs || !fanout || !route || !route.IsValid()
			|| route.m_Source.m_sProfileId != RICON_MediaPcmTestProfile.PROFILE_ID
			|| !RICON_MediaWireV1.ValidRange(firstSequence, firstSampleIndex, RICON_MediaPcmTestProfile.FRAME_SAMPLES)) return false;
		return PrepareRouteInstall(fanout, route, firstSequence, firstSampleIndex, deadlineMs, nowMs, true);
	}

	bool HasGameVoiceInstall(RICON_MediaEgressRoute route)
	{
		return m_Publication && m_Publication.HasInstall(route);
	}

	protected bool PrepareRouteInstall(RICON_MediaFanout fanout, RICON_MediaEgressRoute route, int firstSequence,
		int firstSampleIndex, int deadlineMs, int nowMs, bool early = false)
	{
		int cutover;
		if (!fanout.ReadWireInstall(route, nowMs, cutover, m_Lifecycle, m_Bridge) || firstSampleIndex < cutover) return false;
		SCR_PlayerController recipient = ResolveRecipient(route);
		if (!recipient) return false;
		// Branch and geometry are valid at the committed pump tick. Publication and ACK share the current authority clock.
		int authorityNowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		if (authorityNowMs < nowMs || authorityNowMs >= deadlineMs) return false;
		if (m_Publication.CanSend(route, firstSequence, firstSampleIndex, authorityNowMs)) return true;
		if (m_Publication.IsInstallExpired(route, authorityNowMs))
		{
			if (!fanout.RetireExpiredWireInstall(this, route, nowMs)) RetireBranch(route, nowMs);
			return false;
		}

		int seq = m_Publication.Begin(route, firstSequence, firstSampleIndex, authorityNowMs);
		if (seq <= 0) return false;
		if (!recipient.RICON_SubmitMediaWireControlV1(this, fanout, route, seq, true, firstSequence, firstSampleIndex, nowMs))
		{
			int refusedAtMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
			if (refusedAtMs >= authorityNowMs) m_Publication.Abandon(route, seq, refusedAtMs);
		}
		else if (early && RICON_RadioDev.Enabled())
		{
			PrintFormat("[RICON_DEV] VOICE prime route=%1 listener=%2 stream=%3 firstSequence=%4 firstSample=%5",
				route.m_iRouteId, route.m_iListenerPlayerId, route.m_Source.m_iStreamId, firstSequence, firstSampleIndex);
		}
		return false;
	}

	//! The trusted fanout calls this synchronously with its exact admitted queue item.
	override bool Send(RICON_MediaEgressItem item)
	{
		if (!item || m_SendingGameMediaPacket) return false;
		if (m_GameMediaPackets) return AddGameMediaFrame(item);
		SCR_PlayerController recipient = ResolveRecipient(item.m_Route);
		if (!recipient) return false;
		if (m_bHistoricalRf)
		{
			if (m_SendingRfV3Item) return false;
			m_SendingRfV3Item = item;
			bool submitted = recipient.RICON_SubmitMediaWireRfV3(this, item);
			m_SendingRfV3Item = null;
			return submitted;
		}
		if (!m_sRfTimebaseId.IsEmpty()) return recipient.RICON_SubmitMediaWireRfV2(this, item);
		return recipient.RICON_SubmitMediaWireV1(this, item);
	}

	bool BeginGameMediaPackets(RICON_MediaFanout fanout, int nowMs)
	{
		if (!fanout || nowMs < 0 || m_GameMediaFanout || m_SendingGameMediaPacket
			|| !m_bHistoricalRf || m_sRfTimebaseId != "game-open-rf" || !IsCurrent()) return false;
		m_GameMediaFanout = fanout;
		m_iGameMediaTick = nowMs;
		m_GameMediaPackets = new map<int, ref RICON_GameMediaPacketItems>();
		m_iGameMediaSentFrames = 0;
		m_iGameMediaSentPackets = 0;
		return true;
	}

	protected bool AddGameMediaFrame(RICON_MediaEgressItem item)
	{
		RICON_MediaEgressRoute route = item.m_Route;
		if (!route || !route.IsValid() || route.m_Source.m_sProfileId != RICON_MediaPcmTestProfile.PROFILE_ID || !IsCurrent()) return false;
		RICON_GameMediaPacketItems packet = m_GameMediaPackets.Get(route.m_iPolicyRevision);
		if (!packet)
		{
			packet = new RICON_GameMediaPacketItems();
			packet.m_Route = route.CloneRoute();
			m_GameMediaPackets.Set(route.m_iPolicyRevision, packet);
		}
		if (!packet.m_Route.Same(route) || packet.m_Items.Count() >= RICON_GameMediaPacket.MAX_FRAMES) return false;
		packet.m_Items.Insert(item);
		if (packet.m_Items.Count() == RICON_GameMediaPacket.MAX_FRAMES) m_ReadyGameMediaPacket = packet;
		return true;
	}

	bool HasReadyGameMediaPacket() { return m_ReadyGameMediaPacket != null; }

	bool CollectsGameMediaPackets(RICON_MediaFanout fanout)
	{
		return m_GameMediaPackets && m_GameMediaFanout == fanout && !m_ReadyGameMediaPacket && !m_SendingGameMediaPacket;
	}

	void FlushReadyGameMediaPacket()
	{
		ref RICON_GameMediaPacketItems packet = m_ReadyGameMediaPacket;
		m_ReadyGameMediaPacket = null;
		if (packet) FlushGameMediaPacket(packet);
	}

	protected void FlushGameMediaPacket(RICON_GameMediaPacketItems packet)
	{
		if (packet.m_Items.IsEmpty()) return;
		SCR_PlayerController recipient = ResolveRecipient(packet.m_Route);
		if (recipient)
		{
			m_SendingGameMediaPacket = packet;
			int submitted = recipient.RICON_SubmitGameMediaPacket(this, packet);
			m_SendingGameMediaPacket = null;
			if (submitted > 0)
			{
				m_iGameMediaSentFrames += submitted;
				m_iGameMediaSentPackets++;
			}
		}
		packet.m_Items.Clear();
	}

	int EndGameMediaPackets(bool flush, out int sentPackets)
	{
		ref map<int, ref RICON_GameMediaPacketItems> packets = m_GameMediaPackets;
		m_GameMediaPackets = null;
		m_ReadyGameMediaPacket = null;
		if (flush && packets)
			foreach (RICON_GameMediaPacketItems packet : packets) FlushGameMediaPacket(packet);
		m_GameMediaFanout = null;
		sentPackets = m_iGameMediaSentPackets;
		return m_iGameMediaSentFrames;
	}

	bool AuthorizeGameMediaPacket(SCR_PlayerController recipient, RICON_GameMediaPacketItems packet)
	{
		if (!recipient || !packet || packet != m_SendingGameMediaPacket || !IsCurrent()) return false;
		int cutover;
		if (!m_GameMediaFanout || !m_GameMediaFanout.ReadWireInstall(packet.m_Route, m_iGameMediaTick, cutover, m_Lifecycle, m_Bridge, recipient)
			|| !IsCurrent()) return false;
		int nowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		return nowMs >= m_iGameMediaTick && m_Publication.CanSendPacket(packet.m_Route, packet.m_Items, cutover, nowMs);
	}

	override void RetireBranch(RICON_MediaEgressRoute route, int nowMs)
	{
		if (!IsCurrent()) return;
		int authorityNowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		if (authorityNowMs >= nowMs && authorityNowMs >= 0) RevokeBranch(route, authorityNowMs);
	}

	//! Run once per active RADIO tick, including ticks without an eligible media head.
	void SweepExpiredInstalls(int nowMs)
	{
		array<ref RICON_MediaEgressRoute> expired = {};
		if (!ReadExpiredInstalls(nowMs, expired)) return;
		foreach (RICON_MediaEgressRoute route : expired) RetireBranch(route, nowMs);
	}

	bool ReadExpiredInstalls(int nowMs, array<ref RICON_MediaEgressRoute> expired)
	{
		if (!IsCurrent() || m_RevokeRoute || !expired) return false;
		int authorityNowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		return authorityNowMs >= nowMs && authorityNowMs >= 0 && m_Publication.ReadExpired(authorityNowMs, expired);
	}

	//! Close server admission even when the former recipient is no longer reachable.
	bool RevokeBranch(RICON_MediaEgressRoute route, int nowMs)
	{
		if (!IsCurrent() || m_RevokeRoute) return false;
		int seq = m_Publication.Revoke(route, nowMs);
		if (seq <= 0) return false;
		SCR_PlayerController recipient = ResolveRecipient(route);
		if (!recipient) return false;
		m_RevokeRoute = route;
		m_iRevokeSeq = seq;
		bool submitted = recipient.RICON_SubmitMediaWireControlV1(this, null, route, seq, false, 0, 0, nowMs);
		m_RevokeRoute = null;
		m_iRevokeSeq = 0;
		return submitted;
	}

	bool AuthorizeMedia(SCR_PlayerController recipient, RICON_MediaEgressItem item)
	{
		if (!recipient || !item || !item.m_Block || ResolveRecipient(item.m_Route) != recipient) return false;
		if (m_bHistoricalRf && m_SendingRfV3Item != item) return false;
		int nowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		return nowMs >= 0 && nowMs < item.m_iDeadlineMs && m_Publication.CanSend(item.m_Route,
			item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, nowMs);
	}

	bool AuthorizeControl(SCR_PlayerController recipient, RICON_MediaFanout fanout, RICON_MediaEgressRoute route,
		int controlSeq, bool install, int firstSequence, int firstSampleIndex, int nowMs)
	{
		if (!recipient || controlSeq <= 0 || controlSeq >= int.MAX || ResolveRecipient(route) != recipient) return false;
		if (!install)
			return m_RevokeRoute && m_RevokeRoute.Same(route) && m_iRevokeSeq == controlSeq
				&& firstSequence == 0 && firstSampleIndex == 0;
		int cutover;
		if (!fanout || !fanout.ReadWireInstall(route, nowMs, cutover, m_Lifecycle, m_Bridge) || firstSampleIndex < cutover) return false;
		int authorityNowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		return authorityNowMs >= nowMs && m_Publication.IsPendingInstall(route, controlSeq, firstSequence, firstSampleIndex, authorityNowMs);
	}

	bool ConfirmInstall(SCR_PlayerController sender, int controlSeq, array<int> routeFields, string profileId,
		out RICON_MediaEgressRoute route, out int firstSampleIndex, string rfTimebaseId = "", int wireVersion = 0)
	{
		route = null;
		firstSampleIndex = 0;
		if (!sender || !IsCurrent() || rfTimebaseId != m_sRfTimebaseId) return false;
		if (wireVersion == 0)
		{
			wireVersion = 1;
			if (!rfTimebaseId.IsEmpty()) wireVersion = 2;
		}
		if (wireVersion != GetWireVersion()) return false;
		int firstSequence;
		route = RICON_MediaWireControlV1.DecodeRoute(routeFields, profileId, firstSequence, firstSampleIndex);
		if (ResolveRecipient(route) != sender) return false;
		int nowMs = m_Bridge.ReadWireAuthorityTime(m_Lifecycle);
		return nowMs >= 0 && m_Publication.Confirm(route, controlSeq, firstSequence, firstSampleIndex, nowMs);
	}

	bool IsCurrent()
	{
		return !m_bClosed && m_Publication && m_Bridge && m_Bridge.MatchesLifecycle(m_Lifecycle);
	}

	protected SCR_PlayerController ResolveRecipient(RICON_MediaEgressRoute route)
	{
		if (!IsCurrent() || !route || !route.IsValid() || route.m_Source.m_iSessionEpoch != m_Lifecycle.GetSessionEpoch()) return null;
		return m_Bridge.ResolveRemoteRecipient(route.m_iListenerPlayerId, route.m_iListenerConnectionId,
			route.m_iListenerGeneration, route.m_iListenerEntityId);
	}

	void Close()
	{
		m_bClosed = true;
		if (m_Publication) m_Publication.Close();
		m_Publication = null;
		m_RevokeRoute = null;
		m_SendingRfV3Item = null;
		m_GameMediaPackets = null;
		m_ReadyGameMediaPacket = null;
		m_SendingGameMediaPacket = null;
		m_GameMediaFanout = null;
		m_iRevokeSeq = 0;
		m_Bridge = null;
		m_Lifecycle = null;
	}
}

class RICON_GameVoiceAssignment
{
	ref RICON_GameRadioPttContext m_Context;
	RplId m_EntityWitness;
	int m_iStreamId;
	int m_iReceivedLocalMs;
	int m_iFirstRequestedStartMs = -1;
	int m_iFirstReadyLocalMs = -1;
	int m_iWindowFrameCount;
	int m_iRevision, m_iFirstSampleIndex, m_iChallenge;
	int m_iRollingGuardMs;
	int m_iSuccessorOfferMs = -1;
	int m_iSuccessorGuardMs;
	bool m_bNextRequested, m_bExtensionPending;
	bool m_bPromotionPending;
}

class RICON_GameTonePending
{
	RICON_MediaWireReceiver m_Receiver;
	ref RICON_MediaEgressRoute m_Route;
	ref RICON_LocalRxSlot m_Slot;
	int m_iHz, m_iAcceptedAt, m_iCollectUntilMs, m_iKnownFrames, m_iFirstSequence, m_iFirstSample;
	float m_fReferenceDbm;
}

modded class SCR_PlayerController
{
	[RplProp(onRplName: "RICON_ServerVoiceModeChanged", condition: RplCondition.OwnerOnly)]
	protected bool m_bRICON_ServerVoiceExperiment;
	protected ref map<int, ref RICON_GameVoiceAssignment> m_RICON_GameVoiceAssignments;
	protected ref RICON_GameTonePending m_RICON_GameTonePending;
	protected ref RICON_PcmWavePlaybackOwner m_RICON_GameToneWave;
	protected ref RICON_LocalRxSlot m_RICON_GameToneSlot;

	void RICON_EnableServerVoiceExperiment()
	{
		if (!Replication.IsServer() || m_bRICON_ServerVoiceExperiment || !Replication.FindItemId(this).IsValid()) return;
		m_bRICON_ServerVoiceExperiment = true;
		Replication.BumpMe();
	}

	bool RICON_ServerVoiceExperiment()
	{
		return m_bRICON_ServerVoiceExperiment && RICON_IsLocalWireOwner();
	}

	protected void RICON_ServerVoiceModeChanged()
	{
		if (!RICON_ServerVoiceExperiment()) return;
		SCR_VONController hook = SCR_VONController.Cast(FindComponent(SCR_VONController));
		if (hook) hook.RICON_StopStockRadioForServerMode();
		Print("[RICON_STARTUP] mode=SERVER_VOICE_EXPERIMENT");
	}

	bool RICON_AssignGameVoiceStream(RICON_GameRadioPttContext context, int lease, int stream,
		int revision, int firstSampleIndex, int challenge)
	{
		if (!Replication.IsServer() || !RICON_StartupStatusProtocol.InGameVoiceRequested()
			|| !context || !context.IsValid() || context.m_iPlayerId != GetPlayerId() || lease <= 0 || stream <= 0) return false;
		RplId witness = RICON_CurrentWireEntityWitness();
		if (!witness.IsValid()) return false;
		array<int> fields = {};
		RICON_GameRadioPttWire.AppendContext(fields, context);
		Rpc(RpcDo_RICON_AssignGameVoiceStream, context.m_sDomain, fields, witness, lease, stream, revision, firstSampleIndex, challenge);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_AssignGameVoiceStream(string domain, array<int> fields, RplId witness,
		int lease, int stream, int revision, int firstSampleIndex, int challenge)
	{
		if (!RICON_StartupStatusProtocol.InGameVoiceEffective() || !RICON_IsLocalWireOwner()
			|| !fields || fields.Count() != 6 || !witness.IsValid() || lease <= 0 || stream <= 0 || challenge <= 0) return;
		RICON_GameRadioPttContext context = RICON_GameRadioPttWire.ReadContext(domain, fields, 0);
		if (!context || context.m_iPlayerId != GetPlayerId()) return;
		if (!m_RICON_GameVoiceAssignments) m_RICON_GameVoiceAssignments = new map<int, ref RICON_GameVoiceAssignment>();
		RICON_GameVoiceAssignment previous = m_RICON_GameVoiceAssignments.Get(lease);
		bool sameWindow = previous && previous.m_iStreamId == stream && previous.m_iRevision == revision;
		if (sameWindow)
		{
			if (!previous.m_Context.Same(context) || previous.m_EntityWitness != witness
				|| previous.m_iFirstSampleIndex != firstSampleIndex || challenge <= previous.m_iChallenge
				|| previous.m_iFirstReadyLocalMs >= 0) return;
		}
		else if (revision == 1)
		{
			if (firstSampleIndex != 0 || (previous && previous.m_iStreamId == stream)) return;
		}
		else if (revision < 2 || !previous || !previous.m_bNextRequested || previous.m_iStreamId != stream || previous.m_iRevision != revision - 1
			|| !previous.m_Context.Same(context) || previous.m_EntityWitness != witness || challenge <= previous.m_iChallenge
			|| firstSampleIndex != previous.m_iFirstSampleIndex + previous.m_iWindowFrameCount * RICON_MediaPcmTestProfile.FRAME_SAMPLES) return;
		RICON_GameVoiceAssignment assignment = new RICON_GameVoiceAssignment();
		assignment.m_Context = context;
		assignment.m_EntityWitness = witness;
		assignment.m_iStreamId = stream;
		assignment.m_iRevision = revision;
		assignment.m_iFirstSampleIndex = firstSampleIndex;
		assignment.m_iChallenge = challenge;
		assignment.m_iReceivedLocalMs = System.GetTickCount();
		m_RICON_GameVoiceAssignments.Set(lease, assignment);
		if (RICON_RadioDev.Enabled() && revision == 1 && !sameWindow) PrintFormat("[RICON_DEV] TX assigned lease=%1 stream=%2", lease, stream);
	}

	void RICON_RevokeGameVoiceStream(int lease)
	{
		if (Replication.IsServer() && lease > 0) Rpc(RpcDo_RICON_RevokeGameVoiceStream, lease);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RevokeGameVoiceStream(int lease)
	{
		if (!RICON_IsLocalWireOwner() || !m_RICON_GameVoiceAssignments || !m_RICON_GameVoiceAssignments.Contains(lease)) return;
		m_RICON_GameVoiceAssignments.Remove(lease);
		if (RICON_RadioDev.Enabled()) PrintFormat("[RICON_DEV] TX revoked lease=%1", lease);
	}

	protected int RICON_AssignedStreamForHold(RICON_GameRadioPttReply held)
	{
		if (!held || !m_RICON_GameVoiceAssignments) return 0;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		if (!assignment || !assignment.m_Context.Same(held.m_Context)
			|| assignment.m_EntityWitness != RICON_CurrentWireEntityWitness()) return 0;
		return assignment.m_iStreamId;
	}

	//! Snapshot both identifiers before collecting a frame. An assignment may precede the START reply.
	int RICON_ReadHeldGameVoiceStream(out RICON_GameRadioPttReply held)
	{
		held = null;
		if (!RICON_StartupStatusProtocol.InGameVoiceEffective() || !RICON_IsLocalWireOwner()) return 0;
		SCR_VONController hook = SCR_VONController.Cast(FindComponent(SCR_VONController));
		if (!hook) return 0;
		int remaining;
		RICON_GameRadioPttReply current = hook.RICON_ReadPttMetadata(remaining);
		if (!current || remaining <= 0) return 0;
		int stream = RICON_AssignedStreamForHold(current);
		if (stream > 0) held = current;
		return stream;
	}

	int RICON_ReadGameVoiceTestWindow(out RICON_GameRadioPttReply held, out int firstSampleIndex)
	{
		int challenge;
		return RICON_ReadGameVoiceTestOffer(held, firstSampleIndex, challenge);
	}

	//! A retry may keep the same sample range while replacing its clock challenge.
	int RICON_ReadGameVoiceTestOffer(out RICON_GameRadioPttReply held, out int firstSampleIndex, out int challenge)
	{
		firstSampleIndex = -1;
		challenge = 0;
		int stream = RICON_ReadHeldGameVoiceStream(held);
		if (stream > 0)
		{
			RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
			firstSampleIndex = assignment.m_iFirstSampleIndex;
			challenge = assignment.m_iChallenge;
		}
		return stream;
	}

	bool RICON_RequestNextVoiceTestWindow()
	{
		RICON_GameRadioPttReply held;
		int stream = RICON_ReadHeldGameVoiceStream(held);
		if (stream <= 0) return false;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		if (assignment.m_iFirstReadyLocalMs < 0 || assignment.m_bNextRequested || assignment.m_bExtensionPending || assignment.m_bPromotionPending) return false;
		assignment.m_bNextRequested = true;
		Rpc(RpcAsk_RICON_NextVoiceTestWindow, held.m_Context.m_iEpoch, held.m_iLeaseId, stream, assignment.m_iRevision);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_NextVoiceTestWindow(int epoch, int lease, int stream, int revision)
	{
		if (!Replication.IsServer()) return;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.RequestNextGameVoiceTestWindow(this, epoch, lease, stream, revision);
	}

	bool RICON_RequestRollingVoiceTestExtension()
	{
		RICON_GameRadioPttReply held;
		int stream = RICON_ReadHeldGameVoiceStream(held);
		if (stream <= 0) return false;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		if (assignment.m_iFirstReadyLocalMs < 0 || assignment.m_bNextRequested || assignment.m_bExtensionPending
			|| !RICON_MediaCaptureClock.CanExtendRollingTestWindow(assignment.m_iWindowFrameCount)) return false;
		assignment.m_bExtensionPending = true;
		assignment.m_iSuccessorOfferMs = -1;
		Rpc(RpcAsk_RICON_RollingVoiceTestExtension, held.m_Context.m_iEpoch, held.m_iLeaseId, stream,
			assignment.m_iRevision, assignment.m_iChallenge, assignment.m_iWindowFrameCount);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_RollingVoiceTestExtension(int epoch, int lease, int stream, int revision, int challenge, int priorFrames)
	{
		if (!Replication.IsServer()) return;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.RequestRollingVoiceTestExtension(this, epoch, lease, stream, revision, challenge, priorFrames);
	}

	void RICON_OfferRollingVoiceSuccessorClock(int epoch, int lease, int stream, int revision, int challenge, int offeredMs)
	{
		if (Replication.IsServer()) Rpc(RpcDo_RICON_RollingVoiceSuccessorClock, epoch, lease, stream, revision, challenge, offeredMs);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RollingVoiceSuccessorClock(int epoch, int lease, int stream, int revision, int challenge, int offeredMs)
	{
		RICON_GameRadioPttReply held;
		if (RICON_ReadHeldGameVoiceStream(held) != stream || !held || held.m_iLeaseId != lease || held.m_Context.m_iEpoch != epoch) return;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(lease);
		if (!assignment.m_bExtensionPending || assignment.m_iRevision != revision || assignment.m_iChallenge != challenge
			|| assignment.m_iWindowFrameCount != RICON_MediaCaptureClock.MAX_ROLLING_TEST_FRAMES
			|| offeredMs < 0 || assignment.m_iSuccessorOfferMs >= 0) return;
		assignment.m_iSuccessorOfferMs = offeredMs;
		Rpc(RpcAsk_RICON_RollingVoiceSuccessorClock, epoch, lease, stream, revision, challenge, offeredMs, System.GetTickCount());
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_RollingVoiceSuccessorClock(int epoch, int lease, int stream, int revision, int challenge, int offeredMs, int localWitnessMs)
	{
		if (!Replication.IsServer() || offeredMs < 0 || localWitnessMs < 0) return;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.RequestRollingVoiceTestExtension(this, epoch, lease, stream, revision, challenge,
			RICON_MediaCaptureClock.MAX_ROLLING_TEST_FRAMES, offeredMs, localWitnessMs);
	}

	void RICON_AcknowledgeRollingVoiceTestExtension(int epoch, int lease, int stream, int revision, int challenge, int priorFrames, bool granted,
		int measuredOfferMs = -1, int guardMs = 0)
	{
		if (!Replication.IsServer()) return;
		int replyGuardMs = -1;
		if (granted) replyGuardMs = guardMs;
		Rpc(RpcDo_RICON_RollingVoiceTestExtension, epoch, lease, stream, revision, challenge,
			priorFrames, measuredOfferMs, replyGuardMs);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RollingVoiceTestExtension(int epoch, int lease, int stream, int revision, int challenge, int priorFrames,
		int measuredOfferMs, int replyGuardMs)
	{
		RICON_GameRadioPttReply held;
		if (RICON_ReadHeldGameVoiceStream(held) != stream || !held || held.m_iLeaseId != lease || held.m_Context.m_iEpoch != epoch) return;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(lease);
		if (!assignment.m_bExtensionPending || assignment.m_iRevision != revision || assignment.m_iChallenge != challenge
			|| assignment.m_iWindowFrameCount != priorFrames || !RICON_MediaCaptureClock.CanExtendRollingTestWindow(priorFrames)) return;
		bool granted = replyGuardMs >= 0;
		if (priorFrames == RICON_MediaCaptureClock.MAX_ROLLING_TEST_FRAMES)
		{
			if (measuredOfferMs < 0 || measuredOfferMs != assignment.m_iSuccessorOfferMs) return;
			int marginMs = RICON_MediaCaptureClock.ROLLING_TEST_GUARD_MARGIN_MS;
			if (granted && (replyGuardMs < marginMs || replyGuardMs > RICON_MediaCaptureClock.FIRST_TEST_FRAME_MAX_ROUND_TRIP_MS + marginMs)) return;
			if (granted) assignment.m_iSuccessorGuardMs = replyGuardMs;
		}
		assignment.m_bExtensionPending = false;
		if (granted) assignment.m_iWindowFrameCount += RICON_MediaCaptureClock.ROLLING_TEST_FRAMES;
	}

	bool RICON_RequestRollingVoiceTestPromotion()
	{
		RICON_GameRadioPttReply held;
		int stream = RICON_ReadHeldGameVoiceStream(held);
		if (stream <= 0) return false;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		int sampleSpan = RICON_MediaCaptureClock.MAX_ROLLING_TEST_FRAMES * RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		if (assignment.m_bNextRequested || assignment.m_bExtensionPending || assignment.m_bPromotionPending
			|| assignment.m_iWindowFrameCount != RICON_MediaCaptureClock.PREPARED_ROLLING_TEST_FRAMES
			|| assignment.m_iFirstSampleIndex > int.MAX - sampleSpan) return false;
		assignment.m_bPromotionPending = true;
		Rpc(RpcAsk_RICON_RollingVoiceTestPromotion, held.m_Context.m_iEpoch, held.m_iLeaseId, stream,
			assignment.m_iRevision, assignment.m_iChallenge, assignment.m_iFirstSampleIndex + sampleSpan);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_RollingVoiceTestPromotion(int epoch, int lease, int stream, int revision, int challenge, int firstSampleIndex)
	{
		if (!Replication.IsServer()) return;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.RequestRollingVoiceTestPromotion(this, epoch, lease, stream, revision, challenge, firstSampleIndex);
	}

	void RICON_AcknowledgeRollingVoiceTestPromotion(int epoch, int lease, int stream, int revision, int challenge, int firstSampleIndex, int nextChallenge)
	{
		if (Replication.IsServer()) Rpc(RpcDo_RICON_RollingVoiceTestPromotion, epoch, lease, stream, revision, challenge, firstSampleIndex, nextChallenge);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RollingVoiceTestPromotion(int epoch, int lease, int stream, int revision, int challenge, int firstSampleIndex, int nextChallenge)
	{
		RICON_GameRadioPttReply held;
		if (RICON_ReadHeldGameVoiceStream(held) != stream || !held || held.m_iLeaseId != lease || held.m_Context.m_iEpoch != epoch) return;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(lease);
		int sampleSpan = RICON_MediaCaptureClock.MAX_ROLLING_TEST_FRAMES * RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		int duration = RICON_MediaCaptureClock.MAX_ROLLING_TEST_FRAMES * RICON_MediaCaptureClock.FIRST_TEST_FRAME_MS;
		if (!assignment.m_bPromotionPending || assignment.m_iRevision != revision || assignment.m_iChallenge != challenge
			|| assignment.m_iWindowFrameCount != RICON_MediaCaptureClock.PREPARED_ROLLING_TEST_FRAMES
			|| assignment.m_iFirstSampleIndex > int.MAX - sampleSpan || firstSampleIndex != assignment.m_iFirstSampleIndex + sampleSpan
			|| assignment.m_iFirstRequestedStartMs < 0 || assignment.m_iFirstRequestedStartMs > int.MAX - duration
			|| (nextChallenge != 0 && nextChallenge <= challenge)) return;
		assignment.m_bPromotionPending = false;
		if (nextChallenge == 0) return;
		assignment.m_iChallenge = nextChallenge;
		assignment.m_iFirstSampleIndex = firstSampleIndex;
		assignment.m_iFirstRequestedStartMs += duration;
		assignment.m_iWindowFrameCount = RICON_MediaCaptureClock.ROLLING_TEST_FRAMES;
		assignment.m_iRollingGuardMs = assignment.m_iSuccessorGuardMs;
		assignment.m_iSuccessorOfferMs = -1;
		assignment.m_iSuccessorGuardMs = 0;
	}

	//! Report the elapsed synthetic window, without PCM.
	bool RICON_ConfirmFirstVoiceTestFrame(RICON_GameRadioPttReply capturedStart, int stream, int localStartMs, int frameCount = 1, int firstSampleIndex = 0)
	{
		if (frameCount < 1 || frameCount > RICON_MediaCaptureClock.GAME_TEST_CAPTURE_MAX_FRAMES) return false;
		return RICON_ReportGameVoiceTestClock(capturedStart, stream, localStartMs, frameCount, firstSampleIndex);
	}

	bool RICON_ConfirmRollingVoiceTestClock(RICON_GameRadioPttReply capturedStart, int stream, int localStartMs, int firstSampleIndex = 0)
	{
		return RICON_ReportGameVoiceTestClock(capturedStart, stream, localStartMs, 0, firstSampleIndex);
	}

	protected bool RICON_ReportGameVoiceTestClock(RICON_GameRadioPttReply capturedStart, int stream, int localStartMs, int frameCount, int firstSampleIndex)
	{
		if (stream <= 0 || localStartMs < 0 || !RICON_GameRadioInputOwner.ValidPttMetadata(capturedStart)) return false;
		RICON_GameRadioPttReply held;
		if (RICON_ReadHeldGameVoiceStream(held) != stream || !held || !held.m_Context.Same(capturedStart.m_Context)
			|| held.m_iLeaseId != capturedStart.m_iLeaseId || held.m_iHoldToken != capturedStart.m_iHoldToken
			|| held.m_iRequestId != capturedStart.m_iRequestId) return false;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		int nowMs = System.GetTickCount();
		if (!assignment || assignment.m_iFirstSampleIndex != firstSampleIndex
			|| assignment.m_iReceivedLocalMs < 0 || assignment.m_iReceivedLocalMs > localStartMs || nowMs < localStartMs
			|| nowMs - localStartMs < frameCount * RICON_MediaCaptureClock.FIRST_TEST_FRAME_MS
			|| nowMs - assignment.m_iReceivedLocalMs > RICON_MediaCaptureClock.FIRST_TEST_FRAME_MAX_ROUND_TRIP_MS) return false;
		if (assignment.m_iFirstRequestedStartMs < 0)
		{
			assignment.m_iFirstRequestedStartMs = localStartMs;
			assignment.m_iWindowFrameCount = frameCount;
			if (frameCount == 0) assignment.m_iWindowFrameCount = RICON_MediaCaptureClock.ROLLING_TEST_FRAMES;
		}
		Rpc(RpcAsk_RICON_ConfirmFirstVoiceTestFrame, held.m_Context.m_iEpoch, held.m_iLeaseId, stream, localStartMs,
			frameCount, assignment.m_iRevision, assignment.m_iChallenge);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_ConfirmFirstVoiceTestFrame(int epoch, int lease, int stream, int localStartMs,
		int frameCount, int revision, int challenge)
	{
		if (!Replication.IsServer()) return;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.ConfirmGameVoiceTestFrame(this, epoch, lease, stream, localStartMs, frameCount, revision, challenge);
	}

	void RICON_AcknowledgeFirstVoiceTestFrame(int epoch, int lease, int stream, int localStartMs, int frameCount, int revision, int challenge)
	{
		if (Replication.IsServer()) Rpc(RpcDo_RICON_AcknowledgeFirstVoiceTestFrame, epoch, lease, stream, localStartMs, frameCount, revision, challenge);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_AcknowledgeFirstVoiceTestFrame(int epoch, int lease, int stream, int localStartMs,
		int frameCount, int revision, int challenge)
	{
		if (RICON_MediaCaptureClock.IsRollingTestWindow(frameCount)) return;
		RICON_ApplyGameVoiceClockAck(epoch, lease, stream, localStartMs, frameCount, revision, challenge, 0);
	}

	void RICON_AcknowledgeRollingVoiceTestClock(int epoch, int lease, int stream, int localStartMs, int revision, int challenge, int guardMs)
	{
		if (Replication.IsServer()) Rpc(RpcDo_RICON_AcknowledgeRollingVoiceTestClock, epoch, lease, stream, localStartMs, revision, challenge, guardMs);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_AcknowledgeRollingVoiceTestClock(int epoch, int lease, int stream, int localStartMs, int revision, int challenge, int guardMs)
	{
		int marginMs = RICON_MediaCaptureClock.ROLLING_TEST_GUARD_MARGIN_MS;
		if (guardMs < marginMs || guardMs > RICON_MediaCaptureClock.FIRST_TEST_FRAME_MAX_ROUND_TRIP_MS + marginMs) return;
		RICON_ApplyGameVoiceClockAck(epoch, lease, stream, localStartMs, RICON_MediaCaptureClock.ROLLING_TEST_FRAMES, revision, challenge, guardMs);
	}

	protected void RICON_ApplyGameVoiceClockAck(int epoch, int lease, int stream, int localStartMs, int frameCount, int revision, int challenge, int guardMs)
	{
		if (!RICON_IsLocalWireOwner() || localStartMs < 0 || !m_RICON_GameVoiceAssignments) return;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(lease);
		if (!assignment || assignment.m_Context.m_iEpoch != epoch || assignment.m_iStreamId != stream
			|| assignment.m_iFirstRequestedStartMs != localStartMs || assignment.m_iFirstReadyLocalMs >= 0
			|| assignment.m_iWindowFrameCount != frameCount || assignment.m_iRevision != revision || assignment.m_iChallenge != challenge
			|| assignment.m_EntityWitness != RICON_CurrentWireEntityWitness()) return;
		assignment.m_iRollingGuardMs = guardMs;
		assignment.m_iFirstReadyLocalMs = System.GetTickCount();
	}

	int RICON_ReadRollingVoiceTestGuardMs(RICON_GameRadioPttReply held, int stream)
	{
		if (stream <= 0 || RICON_AssignedStreamForHold(held) != stream) return -1;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		if (!RICON_MediaCaptureClock.IsRollingTestWindow(assignment.m_iWindowFrameCount) || assignment.m_iFirstReadyLocalMs < 0) return -1;
		return RICON_RollingGuardForAssignment(assignment);
	}

	int RICON_ReadRollingVoiceTestFrameCount(RICON_GameRadioPttReply held, int stream)
	{
		if (RICON_ReadRollingVoiceTestGuardMs(held, stream) < 0) return 0;
		return m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId).m_iWindowFrameCount;
	}

	protected static int RICON_RollingGuardForAssignment(RICON_GameVoiceAssignment assignment)
	{
		if (assignment.m_iWindowFrameCount == RICON_MediaCaptureClock.PREPARED_ROLLING_TEST_FRAMES)
			return Math.Max(assignment.m_iRollingGuardMs, assignment.m_iSuccessorGuardMs);
		return assignment.m_iRollingGuardMs;
	}

	protected bool RICON_IsAssignedFrameReady(RICON_GameRadioPttReply held, int stream, int sequence, int firstSampleIndex)
	{
		if (RICON_AssignedStreamForHold(held) != stream) return false;
		RICON_GameVoiceAssignment assignment = m_RICON_GameVoiceAssignments.Get(held.m_iLeaseId);
		int samples = RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		if (sequence != firstSampleIndex / samples + 1 || firstSampleIndex % samples != 0
			|| firstSampleIndex < assignment.m_iFirstSampleIndex
			|| (firstSampleIndex - assignment.m_iFirstSampleIndex) / samples >= assignment.m_iWindowFrameCount) return false;
		int nowMs = System.GetTickCount();
		if (RICON_MediaCaptureClock.IsRollingTestWindow(assignment.m_iWindowFrameCount))
		{
			int relativeSequence = (firstSampleIndex - assignment.m_iFirstSampleIndex) / samples + 1;
			int captureEndOffset = relativeSequence * RICON_MediaCaptureClock.FIRST_TEST_FRAME_MS + RICON_RollingGuardForAssignment(assignment);
			if (nowMs - assignment.m_iFirstRequestedStartMs < captureEndOffset) return false;
		}
		// The server expands the upper bound by 1 ms.
		return assignment.m_iFirstReadyLocalMs >= 0 && nowMs >= assignment.m_iFirstReadyLocalMs
			&& nowMs - assignment.m_iFirstReadyLocalMs >= 2;
	}
	protected RICON_MediaRpcTransport m_RICON_WireAckTransport;
	protected ref RICON_MediaWireReceiver m_RICON_WireReceiver;
	protected ref RICON_LocalRxOwner m_RICON_LocalRx;
	protected BaseWorld m_RICON_LocalRxWorld;
	protected IEntity m_RICON_LocalRxEntity;
	protected BaseWorld m_RICON_WireWorld;
	protected IEntity m_RICON_WireEntity;
	protected int m_iRICON_WireEpoch, m_iRICON_WirePlayer, m_iRICON_WireConnection, m_iRICON_WireGeneration, m_iRICON_WireEntityId;
	protected RICON_CommsManagerComponent m_RICON_RelayAckManager;
	protected ref RICON_RelayWireReceiver m_RICON_RelayReceiver;
	protected ref RICON_RelayLocalPlayout m_RICON_RelayPlayout;
	protected ref RICON_RelayOutputQueue m_RICON_RelayOutputQueue;
	protected int m_iRICON_RelayWakeSerial;
	protected bool m_bRICON_RelayPlayoutUsed;
	protected float m_fRICON_RelayReferenceDbm;
	protected ref RICON_RelayDestination m_RICON_RelayDestination;
	protected BaseWorld m_RICON_RelayWorld;
	protected IEntity m_RICON_RelayEntity;
	protected int m_iRICON_RelayEpoch, m_iRICON_RelayWidth;
	protected int m_iRICON_DevDirectRaw, m_iRICON_DevDirectAccepted, m_iRICON_DevRelayRaw, m_iRICON_DevRelayAccepted;
	protected string m_sRICON_DevLastMedia = "none";
	protected int m_iRICON_DevLastMediaLog = -1;
	protected string m_sRICON_DevPriorCounts;

	void RICON_AppendDevMedia(array<string> lines)
	{
		if (!RICON_IsLocalWireOwner()) { lines.Insert("RX media: no local wire owner"); return; }
		string counts = string.Format("RX frames raw/accepted  direct=%1/%2  relay=%3/%4  last=%5",
			m_iRICON_DevDirectRaw, m_iRICON_DevDirectAccepted, m_iRICON_DevRelayRaw, m_iRICON_DevRelayAccepted, m_sRICON_DevLastMedia);
		lines.Insert(counts);
		lines.Insert(string.Format("RX owners  wire=%1  direct playout=%2  relay=%3  relay playout=%4",
			m_RICON_WireReceiver != null, m_RICON_LocalRx != null, m_RICON_RelayReceiver != null, m_RICON_RelayPlayout != null));
		int nowMs = System.GetTickCount();
		if (counts != m_sRICON_DevPriorCounts && (m_iRICON_DevLastMediaLog < 0 || nowMs - m_iRICON_DevLastMediaLog >= 1000))
		{
			m_iRICON_DevLastMediaLog = nowMs;
			m_sRICON_DevPriorCounts = counts;
			Print("[RICON_DEV] CLIENT " + counts);
		}
	}

	//! Test PCM producer. Capture the START receipt before collecting samples. True means local RPC submission.
	bool RICON_SubmitHeldRadioTestPcm(RICON_GameRadioPttReply capturedStart, int streamId, int sequence, int firstSampleIndex, array<int> samples)
	{
		return RICON_SubmitHeldTestFrames(capturedStart, streamId, sequence, firstSampleIndex, samples, 1, false) == 1;
	}

	bool RICON_SubmitAssignedRadioTestPcm(RICON_GameRadioPttReply capturedStart, int streamId, int sequence, int firstSampleIndex, array<int> samples)
	{
		return RICON_SubmitHeldTestFrames(capturedStart, streamId, sequence, firstSampleIndex, samples, 1, true) == 1;
	}

	//! Feed one contiguous PCM16/8 kHz block from an assigned test window. Returns the number of locally submitted frames.
	int RICON_SubmitAssignedRadioPcmWindow(RICON_GameRadioPttReply capturedStart, int streamId, int firstSequence,
		int firstSampleIndex, array<int> samples)
	{
		if (!samples) return 0;
		return RICON_SubmitHeldTestFrames(capturedStart, streamId, firstSequence, firstSampleIndex, samples,
			samples.Count() / RICON_MediaPcmTestProfile.FRAME_SAMPLES, true);
	}

	protected int RICON_SubmitHeldTestFrames(RICON_GameRadioPttReply capturedStart, int streamId, int sequence, int firstSampleIndex,
		array<int> samples, int frames, bool requireAssignedStream)
	{
		int frameSamples = RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		if (!RICON_StartupStatusProtocol.InGameVoiceEffective() || !RICON_IsLocalWireOwner() || streamId <= 0
			|| frames < 1 || frames > RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES || sequence > int.MAX - frames
			|| !RICON_MediaWireV1.ValidRange(sequence, firstSampleIndex, frames * frameSamples)
			|| !RICON_GameRadioInputOwner.ValidPttMetadata(capturedStart)) return 0;
		SCR_VONController hook = SCR_VONController.Cast(FindComponent(SCR_VONController));
		if (!hook) return 0;
		ref array<int> payload = RICON_MediaPcmTestProfile.Encode(samples, frames);
		if (!payload) return 0;

		// Reading the current hold can pump input callbacks. Keep the original selection across that call.
		ref RICON_GameRadioPttReply expected = capturedStart.CloneReply();
		int remainingMs;
		ref RICON_GameRadioPttReply current = hook.RICON_ReadPttMetadata(remainingMs);
		if (!current || remainingMs <= 0 || !expected.m_Context.Same(current.m_Context)
			|| (requireAssignedStream && !RICON_IsAssignedFrameReady(current, streamId, sequence, firstSampleIndex))
			|| expected.m_iRequestId != current.m_iRequestId || expected.m_iHoldToken != current.m_iHoldToken
			|| expected.m_iLeaseId != current.m_iLeaseId || expected.m_iDeviceId != current.m_iDeviceId
			|| expected.m_iIndex != current.m_iIndex || expected.m_iRxGeneration != current.m_iRxGeneration
			|| expected.m_iNetworkId != current.m_iNetworkId || expected.m_iChannelId != current.m_iChannelId) return 0;
		if (frames == 1)
		{
			if (RICON_SubmitOpenRadioPcm(current.m_Context.m_iEpoch, current.m_iLeaseId, streamId, sequence, firstSampleIndex, payload)) return 1;
			return 0;
		}
		int lastOffset = frames - 1;
		if (!RICON_IsAssignedFrameReady(current, streamId, sequence + lastOffset, firstSampleIndex + lastOffset * frameSamples)) return 0;
		array<int> packet = RICON_MediaPcmTestProfile.PackWindow(payload);
		if (!packet || !RICON_IsLocalWireOwner()) return 0;
		Rpc(RpcAsk_RICON_OpenRadioPcmPacket, current.m_Context.m_iEpoch, current.m_iLeaseId, streamId, sequence, firstSampleIndex, packet);
		return frames;
	}

	//! Возвращает успешность вызова RPC. Допуск и доставка определяются сервером.
	bool RICON_SubmitOpenRadioPcm(int epoch, int leaseId, int streamId, int sequence, int firstSampleIndex, array<int> payload)
	{
		if (!RICON_IsLocalWireOwner() || epoch <= 0 || leaseId <= 0 || streamId <= 0 || sequence < 0
			|| firstSampleIndex < 0 || !payload || payload.Count() != RICON_MediaPcmTestProfile.PAYLOAD_BYTES) return false;
		Rpc(RpcAsk_RICON_OpenRadioPcm, epoch, leaseId, streamId, sequence, firstSampleIndex, payload);
		return true;
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Server)]
	protected void RpcAsk_RICON_OpenRadioPcm(int epoch, int leaseId, int streamId, int sequence, int firstSampleIndex, array<int> payload)
	{
		if (!Replication.IsServer() || !payload || payload.Count() != RICON_MediaPcmTestProfile.PAYLOAD_BYTES) return;
		RICON_CommsManagerComponent manager = RICON_CommsManagerComponent.GetInstance();
		if (manager) manager.ReceiveOpenRadioPcm(this, epoch, leaseId, streamId, sequence, firstSampleIndex, payload);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Server)]
	protected void RpcAsk_RICON_OpenRadioPcmPacket(int epoch, int leaseId, int streamId, int firstSequence, int firstSampleIndex, array<int> packet)
	{
		if (!Replication.IsServer()) return;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.ReceiveOpenRadioPcmPacket(this, epoch, leaseId, streamId, firstSequence, firstSampleIndex, packet);
	}

	bool RICON_SubmitRelayReadyRequest(RICON_CommsManagerComponent manager, int epoch)
	{
		if (!Replication.IsServer() || !manager || manager != RICON_CommsManagerComponent.GetInstance()
			|| !manager.AuthorizeRelayReadyRequest(this, epoch)) return false;
		Rpc(RpcDo_RICON_RelayReadyRequest, epoch);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RelayReadyRequest(int epoch)
	{
		if (epoch == m_iRICON_RelayEpoch) RICON_AnnounceRelayWireReady();
	}

	protected void RICON_AnnounceRelayWireReady()
	{
		if (!RICON_IsCurrentRelayWireReceiver()) return;
		array<int> body = RICON_RelayWireReady.Encode(m_iRICON_RelayEpoch, m_RICON_RelayDestination);
		if (body) Rpc(RpcAsk_RICON_RelayReady, body);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_RelayReady(array<int> body)
	{
		if (!Replication.IsServer()) return;
		RICON_CommsManagerComponent manager = RICON_CommsManagerComponent.GetInstance();
		if (manager) manager.ConfirmRelayWireReady(this, body);
	}

	bool RICON_SubmitRelayWireInstall(RICON_CommsManagerComponent manager, RICON_RelayWireGrant grant)
	{
		if (!Replication.IsServer() || !manager || manager != RICON_CommsManagerComponent.GetInstance()) return false;
		array<int> fields = RICON_RelayWireControl.Encode(grant);
		if (!fields || !manager.AuthorizeRelayWireInstall(this, grant)) return false;
		m_RICON_RelayAckManager = manager;
		Rpc(RpcDo_RICON_RelayControl, RICON_RelayWireControl.INSTALL_SEQ, true, fields, grant.m_sTimebaseId);
		return true;
	}

	bool RICON_SubmitRelayWireRevoke(RICON_CommsManagerComponent manager, RICON_RelayWireGrant grant)
	{
		if (!Replication.IsServer() || !manager || manager != m_RICON_RelayAckManager) return false;
		array<int> fields = RICON_RelayWireControl.Encode(grant);
		if (!fields || !manager.AuthorizeRelayWireRevoke(this, grant)) return false;
		m_RICON_RelayAckManager = null;
		Rpc(RpcDo_RICON_RelayControl, RICON_RelayWireControl.REVOKE_SEQ, false, fields, grant.m_sTimebaseId);
		return true;
	}

	bool RICON_SubmitRelayWireMedia(RICON_CommsManagerComponent manager, array<int> body, string timebaseId)
	{
		if (!Replication.IsServer() || !manager || manager != m_RICON_RelayAckManager
			|| !body || body.Count() != RICON_RelayWire.BODY_VALUES || !manager.AuthorizeRelayWireMedia(this, body, timebaseId)) return false;
		Rpc(RpcDo_RICON_RelayMedia, body, timebaseId);
		return true;
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RelayMedia(array<int> body, string timebaseId)
	{
		RICON_OnRelayWireMediaObservation("RAW", body && body.Count() == RICON_RelayWire.BODY_VALUES);
		bool accepted = RICON_IsCurrentRelayWireReceiver()
			&& m_RICON_RelayReceiver.Enqueue(body, timebaseId, m_RICON_RelayDestination, m_iRICON_RelayEpoch, System.GetTickCount());
		if (RICON_RadioDev.Enabled())
		{
			if (m_iRICON_DevRelayRaw < int.MAX) m_iRICON_DevRelayRaw++;
			m_sRICON_DevLastMedia = "RELAY_REJECTED";
			if (accepted)
			{
				if (m_iRICON_DevRelayAccepted < int.MAX) m_iRICON_DevRelayAccepted++;
				m_sRICON_DevLastMedia = "RELAY_ACCEPTED";
			}
		}
		if (accepted) RICON_OnRelayWireMediaObservation("ACCEPTED", true);
	}

	//! Observation only. Kept separate from direct wire probes and never includes PCM.
	protected void RICON_OnRelayWireMediaObservation(string stage, bool expectedBodySize)
	{
	}

	//! Trusted presentation owner drains only the live attached receiver.
	RICON_RelayWireFrame RICON_TakeRelayWireFrame()
	{
		if (m_bRICON_RelayPlayoutUsed || !RICON_IsCurrentRelayWireReceiver()) return null;
		return m_RICON_RelayReceiver.Take(System.GetTickCount());
	}

	//! Opt-in owner-side pump for a bound and installed relay stream. No implicit audio sink.
	bool RICON_StartRelayPlayout(int delayMs, int prepareLeadMs, int maxPerWake, float referenceDbm)
	{
		if (m_bRICON_RelayPlayoutUsed || !RICON_IsCurrentRelayWireReceiver() || !m_RICON_RelayReceiver.IsPresentationActive()
			|| !RICON_Num.IsFinite(referenceDbm) || m_iRICON_RelayWakeSerial >= int.MAX) return false;
		ScriptCallQueue queue = GetGame().GetCallqueue();
		if (!queue) return false;
		RICON_RelayLocalPlayout playout = new RICON_RelayLocalPlayout();
		if (!playout.Configure(m_RICON_RelayReceiver, delayMs, prepareLeadMs, maxPerWake)) return false;
		RICON_RelayOutputQueue output = new RICON_RelayOutputQueue();
		if (!output.Configure(m_iRICON_RelayEpoch, m_RICON_RelayDestination, 16, System.GetTickCount())) return false;
		m_RICON_RelayPlayout = playout;
		m_RICON_RelayOutputQueue = output;
		m_bRICON_RelayPlayoutUsed = true;
		m_fRICON_RelayReferenceDbm = referenceDbm;
		m_iRICON_RelayWakeSerial++;
		queue.CallLater(RICON_PumpRelayPlayout, RICON_MediaPcmTestProfile.FRAME_DURATION_MS, true, m_iRICON_RelayWakeSerial);
		return true;
	}

	protected void RICON_PumpRelayPlayout(int serial)
	{
		if (!m_RICON_RelayPlayout || serial != m_iRICON_RelayWakeSerial || !RICON_IsCurrentRelayWireReceiver()) return;
		array<ref RICON_SharedRxMixResult> windows = {};
		int skipped;
		string status = m_RICON_RelayPlayout.Pump(System.GetTickCount(), m_fRICON_RelayReferenceDbm, windows, skipped);
		if (status != "OK" && status != "WAIT")
		{
			RICON_StopRelayPlayout();
			return;
		}
		foreach (RICON_SharedRxMixResult window : windows)
		{
			if (!m_RICON_RelayPlayout || serial != m_iRICON_RelayWakeSerial || !RICON_IsCurrentRelayWireReceiver()) return;
			ref RICON_RelayOutputQueue output = m_RICON_RelayOutputQueue;
			if (!output) return;
			output.Offer(window, System.GetTickCount());
		}
	}

	//! The timed sink must commit this exact window or discard it.
	RICON_SharedRxMixResult RICON_TakeRelayOutputWindow()
	{
		if (!m_RICON_RelayOutputQueue || !RICON_IsCurrentRelayWireReceiver()) return null;
		ref RICON_RelayOutputQueue output = m_RICON_RelayOutputQueue;
		return output.Take(System.GetTickCount());
	}

	protected void RICON_StopRelayPlayout()
	{
		if (!m_RICON_RelayPlayout) return;
		if (GetGame() && GetGame().GetCallqueue()) GetGame().GetCallqueue().Remove(RICON_PumpRelayPlayout);
		m_RICON_RelayPlayout.Close();
		m_RICON_RelayPlayout = null;
		if (m_RICON_RelayOutputQueue) m_RICON_RelayOutputQueue.Close();
		m_RICON_RelayOutputQueue = null;
		if (m_RICON_RelayReceiver) m_RICON_RelayReceiver.Close();
	}

	string RICON_PrepareRelayPresentation(int targetMs)
	{
		if (m_bRICON_RelayPlayoutUsed || !RICON_IsCurrentRelayWireReceiver()) return "CLOSED";
		return m_RICON_RelayReceiver.PreparePresentation(targetMs, System.GetTickCount());
	}

	string RICON_StageRelayPresentation(RICON_SharedRxPresentationTimeline timeline, int sequence, int targetMs, float referenceDbm)
	{
		if (m_bRICON_RelayPlayoutUsed || !RICON_IsCurrentRelayWireReceiver()) return "CLOSED";
		return m_RICON_RelayReceiver.StagePresentation(timeline, sequence, targetMs, System.GetTickCount(), referenceDbm);
	}

	bool RICON_AdvanceRelayBeforeSlot(RICON_SharedRxPresentationTimeline timeline, int sequence, int targetMs)
	{
		return !m_bRICON_RelayPlayoutUsed && RICON_IsCurrentRelayWireReceiver()
			&& m_RICON_RelayReceiver.AdvanceBeforeSlot(timeline, sequence, targetMs, System.GetTickCount());
	}

	//! Call synchronously at the RX commit boundary; queued playback needs its own live permit.
	RICON_RelayPresentationWindow RICON_CommitRelayPresentation()
	{
		if (m_bRICON_RelayPlayoutUsed || !RICON_IsCurrentRelayWireReceiver()) return null;
		return m_RICON_RelayReceiver.CommitPresentation(System.GetTickCount());
	}

	//! The trusted client control/bootstrap supplies B's current endpoint independently of the install RPC.
	bool RICON_BindRelayWireReceiver(RICON_RelayDestination destination, int epoch, int width, int wireVersion = 1)
	{
		if (!destination || !destination.IsValid() || epoch <= 0 || epoch >= int.MAX || width < 1 || width > 64
			|| (wireVersion != 1 && wireVersion != 2)
			|| !RICON_IsLocalWireOwner() || GetPlayerId() != destination.m_iPlayerId) return false;
		BaseWorld world = GetGame().GetWorld();
		IEntity entity = GetControlledEntity();
		if (!world || world.IsEditMode() || !entity || entity.IsDeleted() || entity.GetWorld() != world) return false;
		// This transport profile permits one publication per epoch. Keep the fence after detaching.
		if (world == m_RICON_RelayWorld && epoch <= m_iRICON_RelayEpoch) return false;
		RICON_CloseRelayWireReceiver();
		m_RICON_RelayReceiver = new RICON_RelayWireReceiver();
		m_bRICON_RelayPlayoutUsed = false;
		if (!m_RICON_RelayReceiver.ExpectWireVersion(wireVersion) || !m_RICON_RelayReceiver.BindOutputController(this))
		{
			RICON_CloseRelayWireReceiver();
			return false;
		}
		m_RICON_RelayDestination = destination.CloneDestination();
		m_RICON_RelayWorld = world;
		m_RICON_RelayEntity = entity;
		m_iRICON_RelayEpoch = epoch;
		m_iRICON_RelayWidth = width;
		RICON_AnnounceRelayWireReady();
		return true;
	}

	protected bool RICON_IsCurrentRelayWireReceiver()
	{
		if (!m_RICON_RelayReceiver) return false;
		if (!RICON_IsLocalWireOwner() || !m_RICON_RelayWorld || GetGame().GetWorld() != m_RICON_RelayWorld
			|| m_RICON_RelayWorld.IsEditMode() || !m_RICON_RelayEntity || m_RICON_RelayEntity.IsDeleted()
			|| m_RICON_RelayEntity.GetWorld() != m_RICON_RelayWorld || GetControlledEntity() != m_RICON_RelayEntity
			|| GetPlayerId() != m_RICON_RelayDestination.m_iPlayerId)
		{
			RICON_CloseRelayWireReceiver();
			return false;
		}
		return true;
	}

	bool RICON_IsRelayOutputReceiverCurrent(RICON_RelayWireReceiver receiver)
	{
		return receiver && receiver == m_RICON_RelayReceiver && RICON_IsCurrentRelayWireReceiver();
	}

	RICON_SharedRxMixResult RICON_CommitRelaySharedRx(RICON_SharedRxPresentationTimeline timeline, float referenceDbm,
		float noiseRatio, array<int> noiseSamples, out int expiryMs)
	{
		expiryMs = -1;
		if (m_bRICON_RelayPlayoutUsed || !timeline || !RICON_IsCurrentRelayWireReceiver()
			|| !timeline.MatchesReceiver(m_iRICON_RelayEpoch, m_RICON_RelayDestination)) return null;
		int nowMs = System.GetTickCount();
		RICON_RelayPresentationWindow window = m_RICON_RelayReceiver.CommitPresentation(nowMs);
		if (window && timeline.OfferRelay(window, referenceDbm, nowMs) != "ACCEPTED") return null;
		return timeline.Commit(nowMs, nowMs, noiseRatio, noiseSamples, expiryMs);
	}

	protected void RICON_CloseRelayWireReceiver()
	{
		RICON_StopRelayPlayout();
		if (m_RICON_RelayReceiver) m_RICON_RelayReceiver.Close();
		m_RICON_RelayReceiver = null;
		m_RICON_RelayDestination = null;
		m_RICON_RelayEntity = null;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_RelayControl(int controlSeq, bool install, array<int> fields, string timebaseId)
	{
		if (!RICON_IsCurrentRelayWireReceiver()
			|| !m_RICON_RelayReceiver.ApplyControl(controlSeq, install, fields, timebaseId,
				m_RICON_RelayDestination, m_iRICON_RelayEpoch, m_iRICON_RelayWidth)) return;
		if (install) Rpc(RpcAsk_RICON_RelayInstallAck, controlSeq, fields, timebaseId);
		else RICON_CloseRelayWireReceiver();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_RelayInstallAck(int controlSeq, array<int> fields, string timebaseId)
	{
		if (!Replication.IsServer() || !m_RICON_RelayAckManager
			|| m_RICON_RelayAckManager != RICON_CommsManagerComponent.GetInstance()) return;
		m_RICON_RelayAckManager.ConfirmRelayWireInstall(this, controlSeq, fields, timebaseId);
	}

	//! True means handed to Rpc; the engine does not acknowledge receipt here.
	bool RICON_SubmitMediaWireV1(RICON_MediaRpcTransport transport, RICON_MediaEgressItem item)
	{
		if (!Replication.IsServer() || !transport || transport != m_RICON_WireAckTransport) return false;
		if (transport.GetWireVersion() != 1) return false;
		array<int> body = RICON_MediaWireV1.EncodeBody(item);
		if (!body || !transport.AuthorizeMedia(this, item)) return false;
		RICON_MediaEgressRoute route = item.m_Route;
		RICON_MediaStreamBinding source = route.m_Source;

		Rpc(RpcDo_RICON_MediaV1, source.m_iSessionEpoch, source.m_iStreamId, route.m_iRouteId, route.m_iRouteGeneration,
			route.m_iPolicyRevision, item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, body);
		RICON_ObserveMediaWireRoute("MEDIA_SUBMITTED", route, item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, body.Count());
		return true;
	}

	bool RICON_SubmitMediaWireRfV2(RICON_MediaRpcTransport transport, RICON_MediaEgressItem item)
	{
		if (!Replication.IsServer() || !transport || transport != m_RICON_WireAckTransport || !item || !item.m_Block) return false;
		string timebaseId = transport.GetRfTimebaseId();
		if (transport.GetWireVersion() != 2) return false;
		array<int> body = RICON_MediaWireRfV2.EncodeBody(item, item.m_Block.m_RfBudget, timebaseId);
		if (!body || !transport.AuthorizeMedia(this, item)) return false;
		RICON_MediaEgressRoute route = item.m_Route;
		RICON_MediaStreamBinding source = route.m_Source;
		Rpc(RpcDo_RICON_MediaRfV2, source.m_iSessionEpoch, source.m_iStreamId, route.m_iRouteId, route.m_iRouteGeneration,
			route.m_iPolicyRevision, item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, body);
		RICON_ObserveMediaWireRoute("MEDIA_RF_SUBMITTED", route, item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, body.Count());
		return true;
	}

	bool RICON_SubmitMediaWireRfV3(RICON_MediaRpcTransport transport, RICON_MediaEgressItem item)
	{
		if (!Replication.IsServer() || !transport || transport != m_RICON_WireAckTransport) return false;
		if (transport.GetWireVersion() != 3) return false;
		array<int> body = RICON_MediaWireRfV3.EncodeBody(item, transport.GetRfTimebaseId());
		if (!body || !transport.AuthorizeMedia(this, item)) return false;
		RICON_MediaEgressRoute route = item.m_Route;
		RICON_MediaStreamBinding source = route.m_Source;
		Rpc(RpcDo_RICON_MediaRfV3, source.m_iSessionEpoch, source.m_iStreamId, route.m_iRouteId, route.m_iRouteGeneration,
			route.m_iPolicyRevision, item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, body);
		RICON_ObserveMediaWireRoute("MEDIA_RF_V3_SUBMITTED", route, item.m_Block.m_iSequence, item.m_Block.m_iFirstSampleIndex, body.Count());
		return true;
	}

	int RICON_SubmitGameMediaPacket(RICON_MediaRpcTransport transport, RICON_GameMediaPacketItems packet)
	{
		if (!Replication.IsServer() || !transport || transport != m_RICON_WireAckTransport || transport.GetWireVersion() != 3
			|| !packet || !packet.m_Route || packet.m_Items.IsEmpty() || packet.m_Items.Count() > RICON_GameMediaPacket.MAX_FRAMES) return 0;
		array<int> packed = {};
		packed.Reserve(packet.m_Items.Count() * RICON_GameMediaPacket.FRAME_VALUES);
		foreach (RICON_MediaEgressItem item : packet.m_Items)
		{
			if (!RICON_MediaWireRfV3.AppendPackedFrame(packed, item, transport.GetRfTimebaseId())) return 0;
		}
		if (!transport.AuthorizeGameMediaPacket(this, packet)) return 0;
		RICON_MediaEgressRoute route = packet.m_Route;
		RICON_MediaStreamBinding source = route.m_Source;
		Rpc(RpcDo_RICON_GameMediaPacket, source.m_iSessionEpoch, source.m_iStreamId, route.m_iRouteId, route.m_iRouteGeneration,
			route.m_iPolicyRevision, packed);
		foreach (RICON_MediaEgressItem submitted : packet.m_Items)
			RICON_ObserveMediaWireRoute("MEDIA_RF_V3_SUBMITTED", route, submitted.m_Block.m_iSequence,
				submitted.m_Block.m_iFirstSampleIndex, RICON_MediaWireRfV3.MAX_BODY_VALUES);
		return packet.m_Items.Count();
	}

	//! Install reads the active authority branch. Revocation may outlive the branch itself.
	bool RICON_SubmitMediaWireControlV1(RICON_MediaRpcTransport transport, RICON_MediaFanout fanout,
		RICON_MediaEgressRoute route, int controlSeq, bool install, int firstSequence, int firstSampleIndex, int nowMs)
	{
		if (!Replication.IsServer() || !transport) return false;
		if (!install && transport != m_RICON_WireAckTransport) return false;
		if (m_RICON_WireAckTransport && m_RICON_WireAckTransport != transport && m_RICON_WireAckTransport.IsCurrent()) return false;
		array<int> fields = RICON_MediaWireControlV1.EncodeRoute(route, firstSequence, firstSampleIndex);
		if (!fields || !transport.AuthorizeControl(this, fanout, route, controlSeq, install, firstSequence, firstSampleIndex, nowMs)) return false;
		string rfTimebaseId = transport.GetRfTimebaseId();
		int wireVersion = transport.GetWireVersion();
		bool bindInstall = install && wireVersion == 3 && rfTimebaseId == "game-open-rf"
			&& route.m_Source.m_sProfileId == RICON_MediaPcmTestProfile.PROFILE_ID && RICON_StartupStatusProtocol.InGameVoiceRequested();
		RplId entityWitness;
		if (bindInstall)
		{
			entityWitness = RICON_CurrentWireEntityWitness();
			if (!entityWitness.IsValid()) return false;
		}
		if (install) m_RICON_WireAckTransport = transport;
		if (bindInstall) Rpc(RpcDo_RICON_InGameInstallRfV3, entityWitness, controlSeq, fields, route.m_Source.m_sProfileId, rfTimebaseId);
		else if (wireVersion == 3) Rpc(RpcDo_RICON_MediaControlRfV3, controlSeq, install, fields, route.m_Source.m_sProfileId, rfTimebaseId);
		else if (wireVersion == 2) Rpc(RpcDo_RICON_MediaControlRfV2, controlSeq, install, fields, route.m_Source.m_sProfileId, rfTimebaseId);
		else Rpc(RpcDo_RICON_MediaControlV1, controlSeq, install, fields, route.m_Source.m_sProfileId);
		string stage = "REVOKE_SUBMITTED";
		if (install) stage = "INSTALL_SUBMITTED";
		if (wireVersion == 3) stage = "RF_V3_" + stage;
		RICON_ObserveMediaWireRoute(stage, route, controlSeq, firstSampleIndex, fields.Count());
		return true;
	}

	//! Only trusted control may attach its already configured endpoint.
	bool RICON_BindMediaWireReceiver(RICON_MediaWireReceiver receiver, int epoch, int connectionId, int generation, int entityId)
	{
		return RICON_AttachMediaWireReceiver(receiver, epoch, connectionId, generation, entityId, null, 0, 0, 0, RplId.Invalid());
	}

	protected static bool RICON_LaterWireScope(int epoch, int conn, int gen, int entity, int oldEpoch, int oldConn, int oldGen, int oldEntity)
	{
		if (epoch != oldEpoch) return epoch > oldEpoch;
		if (entity <= oldEntity) return false;
		return (conn == oldConn && gen == oldGen) || (conn > oldConn && gen > oldGen);
	}

	protected bool RICON_AttachMediaWireReceiver(RICON_MediaWireReceiver receiver, int epoch, int connectionId, int generation, int entityId,
		RICON_MediaEgressRoute firstRoute, int controlSeq, int firstSequence, int firstSampleIndex, RplId witness)
	{
		ref RICON_MediaWireReceiver prior = m_RICON_WireReceiver;
		if ((prior && !firstRoute) || !receiver || !RICON_IsLocalWireOwner()) return false;
		IEntity entity = GetControlledEntity();
		BaseWorld world = GetGame().GetWorld();
		if (!entity || entity.IsDeleted() || !world || world.IsEditMode() || entity.GetWorld() != world) return false;
		int playerId = GetPlayerId();
		if (!receiver.IsEndpoint(epoch, playerId, connectionId, generation, entityId)) return false;
		if (world == m_RICON_WireWorld && (epoch < m_iRICON_WireEpoch
			|| (epoch == m_iRICON_WireEpoch && entityId <= m_iRICON_WireEntityId))) return false;
		if (!receiver.BindOutputController(this)) return false;
		// The private grant may invoke a trusted virtual listener. Check the current fences only after it returns.
		if (firstRoute && (!receiver.Install(controlSeq, firstRoute, firstSequence, firstSampleIndex)
			|| !receiver.HasInstalledCutover(firstRoute, firstSequence, firstSampleIndex)
			|| m_RICON_WireReceiver != prior || !GetGame() || GetGame().GetWorld() != world || entity.IsDeleted()
			|| GetControlledEntity() != entity || RICON_CurrentWireEntityWitness() != witness || !RICON_IsLocalWireOwner()
			|| GetPlayerId() != playerId || !receiver.IsEndpoint(epoch, playerId, connectionId, generation, entityId))) return false;
		if (firstRoute && world == m_RICON_WireWorld && !RICON_LaterWireScope(epoch, connectionId, generation, entityId,
			m_iRICON_WireEpoch, m_iRICON_WireConnection, m_iRICON_WireGeneration, m_iRICON_WireEntityId)) return false;
		bool retireRelay;
		if (firstRoute && world == m_RICON_RelayWorld)
		{
			if (epoch < m_iRICON_RelayEpoch) return false;
			RICON_RelayDestination relay = m_RICON_RelayDestination;
			if (m_RICON_RelayReceiver && relay)
			{
				retireRelay = m_iRICON_RelayEpoch != epoch || relay.m_iConnectionId != connectionId
					|| relay.m_iPlayerGeneration != generation || relay.m_iEntityId != entityId;
				if (retireRelay && !RICON_LaterWireScope(epoch, connectionId, generation, entityId, m_iRICON_RelayEpoch,
					relay.m_iConnectionId, relay.m_iPlayerGeneration, relay.m_iEntityId)) return false;
			}
		}
		ref RICON_LocalRxOwner oldLocal;
		if (m_RICON_LocalRx && !m_RICON_LocalRx.MatchesIncarnation(epoch, playerId, connectionId, generation, entityId))
		{
			oldLocal = m_RICON_LocalRx;
			m_RICON_LocalRx = null; m_RICON_LocalRxWorld = null; m_RICON_LocalRxEntity = null;
		}
		ref RICON_RelayWireReceiver oldRelay;
		ref RICON_RelayLocalPlayout oldPlayout;
		ref RICON_RelayOutputQueue oldOutput;
		if (retireRelay)
		{
			oldRelay = m_RICON_RelayReceiver; oldPlayout = m_RICON_RelayPlayout; oldOutput = m_RICON_RelayOutputQueue;
			m_RICON_RelayReceiver = null; m_RICON_RelayPlayout = null; m_RICON_RelayOutputQueue = null;
			m_RICON_RelayDestination = null; m_RICON_RelayEntity = null;
			if (oldPlayout && GetGame().GetCallqueue()) GetGame().GetCallqueue().Remove(RICON_PumpRelayPlayout);
		}
		m_RICON_WireReceiver = receiver;
		m_RICON_WireWorld = world;
		m_RICON_WireEntity = entity;
		m_iRICON_WireEpoch = epoch;
		m_iRICON_WirePlayer = playerId;
		m_iRICON_WireConnection = connectionId;
		m_iRICON_WireGeneration = generation;
		m_iRICON_WireEntityId = entityId;
		if (prior) prior.Close();
		if (oldLocal) oldLocal.Close();
		if (oldPlayout) oldPlayout.Close();
		if (oldOutput) oldOutput.Close();
		if (oldRelay) oldRelay.Close();
		return m_RICON_WireReceiver == receiver;
	}

	bool RICON_UnbindMediaWireReceiver(RICON_MediaWireReceiver receiver)
	{
		if (!receiver || receiver != m_RICON_WireReceiver) return false;
		RICON_CloseMediaWireReceiver();
		return true;
	}

	bool RICON_IsOutputReceiverCurrent(RICON_MediaWireReceiver receiver)
	{
		return receiver && receiver == m_RICON_WireReceiver && RICON_IsCurrentWireReceiver();
	}

	//! Trusted drain uses the currently attached receiver, not a cached controller incarnation.
	RICON_QueuedMediaBlock RICON_TakeMediaWire(RICON_MediaWireReceiver receiver, RICON_MediaEgressRoute route)
	{
		if (!receiver || receiver != m_RICON_WireReceiver || !RICON_IsCurrentWireReceiver()) return null;
		RICON_QueuedMediaBlock block = receiver.Take(route, System.GetTickCount());
		if (block)
		{
			string stage = "MEDIA_TAKEN";
			if (receiver.GetWireVersion() == 3) stage = "MEDIA_RF_V3_TAKEN";
			RICON_ObserveMediaWireRoute(stage, route, block.m_iSequence, block.m_iFirstSampleIndex, block.m_Bytes.Count());
		}
		return block;
	}

	//! The active local controller is the only gameplay drain into an attached playout timeline.
	int RICON_DrainMediaWireToPlayout(RICON_MediaWireReceiver receiver, RICON_MediaEgressRoute route,
		RICON_MediaPlayout playout, int maxBlocks)
	{
		if (!receiver || receiver != m_RICON_WireReceiver || !RICON_IsCurrentWireReceiver()) return 0;
		return receiver.DrainToPlayout(route, playout, System.GetTickCount(), maxBlocks);
	}

	RICON_MediaPlayoutDecision RICON_PollMediaWirePlayout(RICON_MediaWireReceiver receiver, RICON_MediaEgressRoute route,
		RICON_MediaPlayout playout)
	{
		if (!receiver || receiver != m_RICON_WireReceiver || !RICON_IsCurrentWireReceiver()) return null;
		return receiver.PollPlayout(route, playout, System.GetTickCount());
	}

	//! Локальный bootstrap открывает физический RX только для уже привязанного сетевого получателя.
	RICON_LocalRxSlot RICON_OpenLocalRx(int epoch, RICON_RelayDestination destination, int anchorMs,
		int sampleIndex, int outputCapacity)
	{
		if (!destination || !destination.IsValid() || !RICON_IsLocalWireOwner()) return null;
		bool directBound = RICON_IsCurrentWireReceiver() && m_RICON_WireReceiver.IsEndpoint(epoch, destination.m_iPlayerId,
			destination.m_iConnectionId, destination.m_iPlayerGeneration, destination.m_iEntityId);
		bool relayBound = RICON_IsCurrentRelayWireReceiver() && m_iRICON_RelayEpoch == epoch && m_RICON_RelayDestination.Same(destination);
		if (!directBound && !relayBound) return null;
		if (m_RICON_LocalRx)
		{
			RICON_IsLocalRxCurrent();
			if (m_RICON_LocalRx && epoch > m_RICON_LocalRx.Epoch()) RICON_CloseLocalRx();
		}
		if (!m_RICON_LocalRx)
		{
			RICON_LocalRxOwner owner = new RICON_LocalRxOwner();
			if (!owner.Configure(epoch, destination, 16)) return null;
			m_RICON_LocalRx = owner;
			m_RICON_LocalRxWorld = GetGame().GetWorld();
			m_RICON_LocalRxEntity = GetControlledEntity();
		}
		if (!m_RICON_LocalRx.MatchesConnection(epoch, destination)) return null;
		return m_RICON_LocalRx.Open(destination, anchorMs, sampleIndex, outputCapacity, System.GetTickCount());
	}

	bool RICON_RevokeLocalRx(RICON_LocalRxSlot slot)
	{
		return RICON_IsLocalRxCurrent() && m_RICON_LocalRx.Revoke(slot);
	}

	RICON_LocalRxDirectTrack RICON_OpenLocalRxDirect(RICON_LocalRxSlot slot, RICON_MediaEgressRoute route, int firstTargetMs, int leadMs)
	{
		if (!RICON_IsLocalRxCurrent() || !m_RICON_LocalRx.IsCurrent(slot) || !RICON_IsCurrentWireReceiver()) return null;
		return slot.OpenDirect(m_RICON_WireReceiver, route, firstTargetMs, leadMs);
	}

	string RICON_StageLocalRxDirect(RICON_LocalRxSlot slot, RICON_LocalRxDirectTrack track, float referenceDbm)
	{
		if (!RICON_IsLocalRxCurrent() || !m_RICON_LocalRx.IsCurrent(slot) || !track || !RICON_IsCurrentWireReceiver()
			|| !track.MatchesReceiver(m_RICON_WireReceiver)) return "CLOSED";
		return slot.StageDirect(track, System.GetTickCount(), referenceDbm);
	}

	string RICON_StageLocalRxRelay(RICON_LocalRxSlot slot, int sequence, int targetMs, float referenceDbm)
	{
		if (!RICON_IsLocalRxCurrent() || !m_RICON_LocalRx.IsCurrent(slot) || m_bRICON_RelayPlayoutUsed
			|| !RICON_IsCurrentRelayWireReceiver()) return "CLOSED";
		if (!slot.Matches(m_iRICON_RelayEpoch, m_RICON_RelayDestination)) return "WRONG_RX";
		return slot.StageRelay(m_RICON_RelayReceiver, sequence, targetMs, System.GetTickCount(), referenceDbm);
	}

	bool RICON_AuthorizeLocalRxOutput(RICON_LocalRxSlot slot, RICON_SharedRxMixResult window)
	{
		return RICON_IsLocalRxCurrent() && m_RICON_LocalRx.IsCurrent(slot)
			&& slot.AuthorizeOutput(window, System.GetTickCount());
	}

	protected bool RICON_IsLocalRxCurrent()
	{
		if (!m_RICON_LocalRx) return false;
		if (RICON_IsLocalWireOwner() && m_RICON_LocalRxWorld && GetGame().GetWorld() == m_RICON_LocalRxWorld
			&& !m_RICON_LocalRxWorld.IsEditMode() && m_RICON_LocalRxEntity && !m_RICON_LocalRxEntity.IsDeleted()
			&& GetControlledEntity() == m_RICON_LocalRxEntity && m_RICON_LocalRxEntity.GetWorld() == m_RICON_LocalRxWorld)
		{
			// Отзыв одной Wire-ветви не удаляет историю поколений физических слотов.
			if (RICON_IsCurrentWireReceiver() && m_RICON_LocalRx.MatchesIncarnation(m_iRICON_WireEpoch, m_iRICON_WirePlayer,
				m_iRICON_WireConnection, m_iRICON_WireGeneration, m_iRICON_WireEntityId)) return true;
			if (RICON_IsCurrentRelayWireReceiver() && m_RICON_LocalRx.MatchesConnection(m_iRICON_RelayEpoch, m_RICON_RelayDestination))
				return true;
			return false;
		}
		RICON_CloseLocalRx();
		return false;
	}

	protected void RICON_CloseLocalRx()
	{
		if (m_RICON_LocalRx) m_RICON_LocalRx.Close();
		m_RICON_LocalRx = null;
		m_RICON_LocalRxWorld = null;
		m_RICON_LocalRxEntity = null;
	}

	override void OnControlledEntityChanged(IEntity from, IEntity to)
	{
		if (from != to)
		{
			RICON_CloseLocalRx();
			m_RICON_RelayAckManager = null;
			RICON_CloseRelayWireReceiver();
		}
		if (from != to) m_RICON_WireAckTransport = null;
		if (from != to && m_RICON_WireReceiver) RICON_CloseMediaWireReceiver();
		super.OnControlledEntityChanged(from, to);
	}

	override protected void OnOwnershipChanged(bool changing, bool becameOwner)
	{
		RICON_CloseLocalRx();
		m_RICON_RelayAckManager = null;
		RICON_CloseRelayWireReceiver();
		m_RICON_WireAckTransport = null;
		if (m_RICON_WireReceiver) RICON_CloseMediaWireReceiver();
		super.OnOwnershipChanged(changing, becameOwner);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MediaV1(int sessionEpoch, int streamId, int routeId, int routeGeneration,
		int policyRevision, int sequence, int firstSampleIndex, array<int> body)
	{
		RICON_ReceiveMediaWire(1, sessionEpoch, streamId, routeId, routeGeneration, policyRevision, sequence, firstSampleIndex, body);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MediaRfV2(int sessionEpoch, int streamId, int routeId, int routeGeneration,
		int policyRevision, int sequence, int firstSampleIndex, array<int> body)
	{
		RICON_ReceiveMediaWire(2, sessionEpoch, streamId, routeId, routeGeneration, policyRevision, sequence, firstSampleIndex, body);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MediaRfV3(int sessionEpoch, int streamId, int routeId, int routeGeneration,
		int policyRevision, int sequence, int firstSampleIndex, array<int> body)
	{
		RICON_ReceiveMediaWire(3, sessionEpoch, streamId, routeId, routeGeneration, policyRevision, sequence, firstSampleIndex, body);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void RpcDo_RICON_GameMediaPacket(int sessionEpoch, int streamId, int routeId, int routeGeneration,
		int policyRevision, array<int> packet)
	{
		int count = RICON_GameMediaPacket.Count(packet);
		for (int frame = 0; frame < count; frame++)
		{
			int sequence, firstSampleIndex;
			array<int> body = RICON_GameMediaPacket.Read(packet, frame, sequence, firstSampleIndex);
			if (body) RICON_ReceiveMediaWire(3, sessionEpoch, streamId, routeId, routeGeneration, policyRevision, sequence, firstSampleIndex, body);
		}
	}

	protected void RICON_ReceiveMediaWire(int wireVersion, int sessionEpoch, int streamId, int routeId, int routeGeneration,
		int policyRevision, int sequence, int firstSampleIndex, array<int> body)
	{
		int length = -1;
		int lengthCap = RICON_MediaWireV1.MAX_PAYLOAD_BYTES + 2;
		string prefix = "MEDIA_";
		if (wireVersion == 3)
		{
			lengthCap = RICON_MediaWireRfV3.MAX_BODY_VALUES + 1;
			prefix = "MEDIA_RF_V3_";
		}
		else if (wireVersion == 2)
		{
			lengthCap = RICON_MediaWireRfV2.MAX_BODY_VALUES + 1;
			prefix = "MEDIA_RF_";
		}
		if (body) length = Math.Min(body.Count(), lengthCap);
		RICON_OnMediaWireObservation(prefix + "RAW", sessionEpoch, streamId, routeId, routeGeneration, policyRevision,
			sequence, firstSampleIndex, length);
		string stage = prefix + "REJECTED";
		bool dev = RICON_RadioDev.Enabled();
		string observed;
		if (dev) observed = stage;
		if (RICON_IsCurrentWireReceiver() && sessionEpoch == m_iRICON_WireEpoch && m_RICON_WireReceiver.GetWireVersion() == wireVersion)
		{
			int nowMs = System.GetTickCount();
			string result;
			if (wireVersion == 3) result = m_RICON_WireReceiver.ReceiveRfV3(sessionEpoch, streamId, routeId, routeGeneration, policyRevision,
				sequence, firstSampleIndex, body, nowMs);
			else if (wireVersion == 2) result = m_RICON_WireReceiver.ReceiveRfV2(sessionEpoch, streamId, routeId, routeGeneration, policyRevision,
				sequence, firstSampleIndex, body, nowMs);
			else result = m_RICON_WireReceiver.Receive(sessionEpoch, streamId, routeId, routeGeneration, policyRevision,
				sequence, firstSampleIndex, body, nowMs);
			if (dev) observed = prefix + result;
			if (result == "ACCEPTED") stage = prefix + "ACCEPTED";
			else if (result == "DUPLICATE" || result == "INVALID_BODY" || result == "FULL")
				RICON_OnMediaWireObservation(prefix + result, sessionEpoch, streamId, routeId, routeGeneration,
					policyRevision, sequence, firstSampleIndex, length);
		}
		if (dev)
		{
			if (m_iRICON_DevDirectRaw < int.MAX) m_iRICON_DevDirectRaw++;
			if (stage == prefix + "ACCEPTED" && m_iRICON_DevDirectAccepted < int.MAX) m_iRICON_DevDirectAccepted++;
			m_sRICON_DevLastMedia = observed;
		}
		RICON_OnMediaWireObservation(stage, sessionEpoch, streamId, routeId, routeGeneration, policyRevision,
			sequence, firstSampleIndex, length);
		if (stage == "MEDIA_RF_V3_ACCEPTED")
			RICON_QueueAcceptedGameTone(streamId, routeId, routeGeneration, policyRevision, sequence, firstSampleIndex, body);
	}

	//! Finite synthetic output. Only the built-in test tones are eligible for filesystem playback.
	protected void RICON_QueueAcceptedGameTone(int stream, int routeId, int routeGeneration, int policy,
		int sequence, int firstSampleIndex, array<int> body)
	{
		string enabled;
		// shortcut: one finite clip in flight, replace with a bounded FIFO when an engine PCM sink exists.
		if (m_RICON_GameToneWave || !RICON_StartupStatusProtocol.InGameVoiceEffective()
			|| !System.GetCLIParam("riconInGameTestToneOutput", enabled) || enabled != "1") return;
		ref RICON_MediaWireReceiver receiver = m_RICON_WireReceiver;
		if (!RICON_IsOutputReceiverCurrent(receiver)) return;
		int sampleCount;
		RICON_MediaCaptureEnvelope capture;
		RICON_MediaRfHistoryEntry history;
		array<int> pcm = RICON_MediaWireRfV3.DecodeBody(sequence, firstSampleIndex, body, sampleCount, capture, history);
		int hz = RICON_MediaPcmTestProfile.MatchOutputTestTone(pcm);
		if (hz == 0 || !history || !history.m_Budget) return;
		ref RICON_MediaEgressRoute route = receiver.ReadRouteForFrame(stream, routeId, routeGeneration, policy);
		if (!route) return;
		ref RICON_GameTonePending pending = m_RICON_GameTonePending;
		int now = System.GetTickCount();
		if (now < 0 || now >= int.MAX - 1000) return;
		int firstSequence, firstSample;
		if (pending)
		{
			if (pending.m_Slot || pending.m_Receiver != receiver || !pending.m_Route.Same(route) || now > pending.m_iCollectUntilMs) return;
			firstSequence = pending.m_iFirstSequence;
			firstSample = pending.m_iFirstSample;
		}
		else if (!receiver.ReadUnclaimedPlayout(route, firstSequence, firstSample, true)
			|| firstSample > int.MAX / 6 - RICON_MediaPcmTestProfile.FRAME_SAMPLES * RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES) return;
		int offset = sequence - firstSequence;
		if (offset < 0 || offset >= RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES
			|| firstSampleIndex != firstSample + offset * RICON_MediaPcmTestProfile.FRAME_SAMPLES) return;
		if (!pending)
		{
			pending = new RICON_GameTonePending();
			pending.m_Route = route;
			pending.m_Receiver = receiver;
			pending.m_iFirstSequence = firstSequence;
			pending.m_iFirstSample = firstSample;
			pending.m_iCollectUntilMs = now + 20;
			m_RICON_GameTonePending = pending;
			GetGame().GetCallqueue().CallLater(RICON_PrepareGameTone, 1, false);
		}
		pending.m_iAcceptedAt = now;
		pending.m_iKnownFrames = pending.m_iKnownFrames | (1 << offset);
		if (offset == 0)
		{
			pending.m_iHz = hz;
			pending.m_fReferenceDbm = history.m_Budget.m_fRxPowerDbm - 6.0206;
		}
	}

	protected void RICON_PrepareGameTone()
	{
		ref RICON_GameTonePending pending = m_RICON_GameTonePending;
		if (!pending) return;
		int now = System.GetTickCount();
		if (now <= 0 || now >= int.MAX - 1000 || now < pending.m_iAcceptedAt || !RICON_IsOutputReceiverCurrent(pending.m_Receiver))
		{
			RICON_DropPendingGameTone();
			return;
		}
		int frameCount;
		while (frameCount < RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES && (pending.m_iKnownFrames & (1 << frameCount)) != 0)
			frameCount++;
		int frameMs = RICON_MediaPcmTestProfile.FRAME_DURATION_MS;
		int spanMs = Math.Max(0, frameCount - 1) * frameMs;
		if (now - pending.m_iAcceptedAt <= spanMs
			|| (pending.m_iKnownFrames != (1 << frameCount) - 1 && now < pending.m_iCollectUntilMs))
		{
			GetGame().GetCallqueue().CallLater(RICON_PrepareGameTone, 1, false);
			return;
		}
		if (frameCount == 0) { RICON_DropPendingGameTone(); return; }
		RICON_MediaEgressRoute route = pending.m_Route;
		int stream = route.m_Source.m_iStreamId;
		int epoch = route.m_Source.m_iSessionEpoch;
		int outputIndex = pending.m_iFirstSample * 6;
		// Allow time for test WAV I/O. The received frames still have to cover each target.
		int firstTargetMs = now + 100;
		ref RICON_LocalRxSlot slot = new RICON_LocalRxSlot();
		if (!slot.Configure(epoch, RICON_RelayDestination.FromRoute(route), firstTargetMs, outputIndex, frameCount, now))
		{
			RICON_DropPendingGameTone();
			return;
		}
		pending.m_Slot = slot;
		// The captured prefix can be prepared in one game update before all of its output targets.
		ref RICON_LocalRxDirectTrack track = slot.OpenDirect(pending.m_Receiver, route, firstTargetMs, firstTargetMs - now + spanMs, true);
		if (!track) { RICON_DropPendingGameTone(); return; }
		for (int frame = 0; frame < frameCount; frame++)
		{
			int target = firstTargetMs + frame * frameMs;
			string prepared = slot.StageDirect(track, now, pending.m_fReferenceDbm);
			if (prepared == "ACCEPTED") prepared = slot.Prepare(target, now);
			if (prepared != "ACCEPTED" || m_RICON_GameTonePending != pending || !RICON_IsOutputReceiverCurrent(pending.m_Receiver))
			{
				RICON_DropPendingGameTone();
				PrintFormat("[RICON_TEST_TONE] state=REFUSED stream=%1 result=%2", stream, prepared);
				return;
			}
		}
		ref RICON_PcmWavePlaybackOwner wave = new RICON_PcmWavePlaybackOwner();
		if (!wave.Configure(epoch, now, 1, 250, now)) { RICON_DropPendingGameTone(); return; }
		m_RICON_GameTonePending = null;
		m_RICON_GameToneSlot = slot;
		m_RICON_GameToneWave = wave;
		int clip;
		string status = slot.PreparePcmPrefix(wave, firstTargetMs, outputIndex, frameCount, now, clip);
		if (status == "OK")
		{
			track.AllowFiniteContinuation();
			status = wave.Submit(epoch, clip, System.GetTickCount());
		}
		if (status == "OK")
			PrintFormat("[RICON_TEST_TONE] state=SUBMITTED stream=%1 route=%2 hz=%3 path=%4 frames=%5 firstSequence=%6",
				stream, route.m_iRouteId, pending.m_iHz, wave.PathForClip(clip), frameCount, pending.m_iFirstSequence);
		else
		{
			wave.Stop(System.GetTickCount());
			PrintFormat("[RICON_TEST_TONE] state=REFUSED stream=%1 result=%2 firstSequence=%3", stream, status, pending.m_iFirstSequence);
		}
		GetGame().GetCallqueue().CallLater(RICON_CollectGameTone, 50, true);
	}

	protected void RICON_DropPendingGameTone()
	{
		if (m_RICON_GameTonePending && m_RICON_GameTonePending.m_Slot) m_RICON_GameTonePending.m_Slot.Close();
		m_RICON_GameTonePending = null;
	}

	protected void RICON_CollectGameTone()
	{
		ref RICON_PcmWavePlaybackOwner wave = m_RICON_GameToneWave;
		if (!wave) return;
		wave.Collect(System.GetTickCount());
		if (wave.Count() > 0) return;
		m_RICON_GameToneWave = null;
		m_RICON_GameToneSlot.Close();
		m_RICON_GameToneSlot = null;
		GetGame().GetCallqueue().Remove(RICON_CollectGameTone);
		Print("[RICON_TEST_TONE] state=COLLECTED");
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MediaControlV1(int controlSeq, bool install, array<int> routeFields, string profileId)
	{
		RICON_ReceiveMediaWireControl(controlSeq, install, routeFields, profileId, "", 1);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MediaControlRfV2(int controlSeq, bool install, array<int> routeFields, string profileId, string rfTimebaseId)
	{
		if (rfTimebaseId.IsEmpty()) return;
		RICON_ReceiveMediaWireControl(controlSeq, install, routeFields, profileId, rfTimebaseId, 2);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MediaControlRfV3(int controlSeq, bool install, array<int> routeFields, string profileId, string rfTimebaseId)
	{
		if (rfTimebaseId.IsEmpty()) return;
		RICON_ReceiveMediaWireControl(controlSeq, install, routeFields, profileId, rfTimebaseId, 3);
	}

	protected RplId RICON_CurrentWireEntityWitness()
	{
		IEntity entity = GetControlledEntity();
		if (!entity || entity.IsDeleted() || !GetGame() || entity.GetWorld() != GetGame().GetWorld()) return RplId.Invalid();
		RplComponent component = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!component || !component.Id().IsValid() || Replication.FindItem(component.Id()) != component) return RplId.Invalid();
		return component.Id();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_InGameInstallRfV3(RplId entityWitness, int controlSeq, array<int> fields, string profileId, string timebaseId)
	{
		int firstSequence, firstSampleIndex;
		RICON_MediaEgressRoute route = RICON_MediaWireControlV1.DecodeRoute(fields, profileId, firstSequence, firstSampleIndex);
		bool created;
		if (!RICON_ApplyInGameInstall(entityWitness, controlSeq, route, firstSequence, firstSampleIndex, timebaseId, created)) return;
		RICON_AckInstalledRoute(controlSeq, fields, route, firstSampleIndex, timebaseId, 3, "RF_V3_");
		if (created) RICON_ObserveMediaWireRoute("RF_V3_ENDPOINT_BOUND", route, controlSeq, firstSampleIndex, fields.Count());
	}

	protected bool RICON_ApplyInGameInstall(RplId entityWitness, int controlSeq, RICON_MediaEgressRoute route, int firstSequence,
		int firstSampleIndex, string timebaseId, out bool created)
	{
		created = false;
		if (!RICON_IsLocalWireOwner() || !entityWitness.IsValid() || RICON_CurrentWireEntityWitness() != entityWitness
			|| controlSeq <= 0 || controlSeq >= int.MAX || !route || !route.IsValid() || route.m_iListenerPlayerId != GetPlayerId()
			|| timebaseId != "game-open-rf" || route.m_Source.m_sProfileId != RICON_MediaPcmTestProfile.PROFILE_ID
			|| !RICON_MediaWireV1.ValidRange(firstSequence, firstSampleIndex, RICON_MediaPcmTestProfile.FRAME_SAMPLES)) return false;
		int epoch = route.m_Source.m_iSessionEpoch;
		if (RICON_IsCurrentWireReceiver() && m_RICON_WireReceiver.IsEndpoint(epoch, GetPlayerId(), route.m_iListenerConnectionId,
			route.m_iListenerGeneration, route.m_iListenerEntityId))
		{
			ref RICON_MediaWireReceiver existing = m_RICON_WireReceiver;
			if (existing.GetWireVersion() != 3 || existing.GetRfTimebaseId() != timebaseId
				|| !existing.Install(controlSeq, route, firstSequence, firstSampleIndex)) return false;
			return RICON_CurrentWireEntityWitness() == entityWitness && RICON_IsOutputReceiverCurrent(existing)
				&& existing.HasInstalledCutover(route, firstSequence, firstSampleIndex);
		}
		if (!RICON_StartupStatusProtocol.InGameVoiceEffective()) return false;
		ref RICON_MediaWireReceiver receiver = new RICON_MediaWireReceiver();
		if (!receiver.Configure(epoch, GetPlayerId(), route.m_iListenerConnectionId, route.m_iListenerGeneration,
			route.m_iListenerEntityId, 16, 64, RICON_MediaCaptureClock.GAME_TEST_CAPTURE_MAX_FRAMES, 250, 4096, timebaseId, true, true)) return false;
		if (!RICON_AttachMediaWireReceiver(receiver, epoch,
			route.m_iListenerConnectionId, route.m_iListenerGeneration, route.m_iListenerEntityId,
			route, controlSeq, firstSequence, firstSampleIndex, entityWitness))
		{
			receiver.Close();
			return false;
		}
		created = RICON_CurrentWireEntityWitness() == entityWitness && RICON_IsOutputReceiverCurrent(receiver)
			&& receiver.HasInstalledCutover(route, firstSequence, firstSampleIndex);
		return created;
	}

	protected void RICON_ReceiveMediaWireControl(int controlSeq, bool install, array<int> routeFields, string profileId,
		string rfTimebaseId, int wireVersion)
	{
		string prefix = "";
		if (wireVersion == 3) prefix = "RF_V3_";
		string stage = "REVOKE_REJECTED";
		if (install) stage = "INSTALL_REJECTED";
		int length = RICON_WireRouteFieldLength(routeFields);
		if (controlSeq <= 0 || controlSeq >= int.MAX || !RICON_IsCurrentWireReceiver()
			|| m_RICON_WireReceiver.GetWireVersion() != wireVersion || m_RICON_WireReceiver.GetRfTimebaseId() != rfTimebaseId)
		{
			RICON_ObserveMediaWireRoute(prefix + stage, null, controlSeq, 0, length);
			return;
		}
		int firstSequence, firstSampleIndex;
		RICON_MediaEgressRoute route = RICON_MediaWireControlV1.DecodeRoute(routeFields, profileId, firstSequence, firstSampleIndex);
		if (!route || !m_RICON_WireReceiver.IsEndpoint(route.m_Source.m_iSessionEpoch, route.m_iListenerPlayerId,
			route.m_iListenerConnectionId, route.m_iListenerGeneration, route.m_iListenerEntityId))
		{
			RICON_ObserveMediaWireRoute(prefix + stage, route, controlSeq, firstSampleIndex, length);
			return;
		}
		if (install && m_RICON_WireReceiver.Install(controlSeq, route, firstSequence, firstSampleIndex))
		{
			RICON_AckInstalledRoute(controlSeq, routeFields, route, firstSampleIndex, rfTimebaseId, wireVersion, prefix);
			return;
		}
		if (!install && firstSequence == 0 && firstSampleIndex == 0 && m_RICON_WireReceiver.Revoke(controlSeq, route))
		{
			stage = "REVOKE_ACCEPTED";
			if (wireVersion == 3)
			{
				if (m_RICON_GameTonePending && m_RICON_GameTonePending.m_Route.Same(route))
					RICON_DropPendingGameTone();
				RICON_CollectGameTone();
			}
		}
		RICON_ObserveMediaWireRoute(prefix + stage, route, controlSeq, firstSampleIndex, length);
	}

	protected void RICON_AckInstalledRoute(int controlSeq, array<int> fields, RICON_MediaEgressRoute route, int firstSampleIndex,
		string rfTimebaseId, int wireVersion, string prefix)
	{
		string profileId = route.m_Source.m_sProfileId;
		if (wireVersion == 3) Rpc(RpcAsk_RICON_MediaInstallAckRfV3, controlSeq, fields, profileId, rfTimebaseId);
		else if (wireVersion == 2) Rpc(RpcAsk_RICON_MediaInstallAckRfV2, controlSeq, fields, profileId, rfTimebaseId);
		else Rpc(RpcAsk_RICON_MediaInstallAckV1, controlSeq, fields, profileId);
		RICON_ObserveMediaWireRoute(prefix + "INSTALL_ACCEPTED", route, controlSeq, firstSampleIndex, fields.Count());
		RICON_ObserveMediaWireRoute(prefix + "ACK_SUBMITTED", route, controlSeq, firstSampleIndex, fields.Count());
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_MediaInstallAckV1(int controlSeq, array<int> routeFields, string profileId)
	{
		RICON_ReceiveMediaWireAck(controlSeq, routeFields, profileId, "", 1);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_MediaInstallAckRfV2(int controlSeq, array<int> routeFields, string profileId, string rfTimebaseId)
	{
		if (rfTimebaseId.IsEmpty()) return;
		RICON_ReceiveMediaWireAck(controlSeq, routeFields, profileId, rfTimebaseId, 2);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_MediaInstallAckRfV3(int controlSeq, array<int> routeFields, string profileId, string rfTimebaseId)
	{
		if (rfTimebaseId.IsEmpty()) return;
		RICON_ReceiveMediaWireAck(controlSeq, routeFields, profileId, rfTimebaseId, 3);
	}

	protected void RICON_ReceiveMediaWireAck(int controlSeq, array<int> routeFields, string profileId, string rfTimebaseId, int wireVersion)
	{
		string stage = "ACK_REJECTED";
		RICON_MediaEgressRoute route;
		int firstSampleIndex = 0;
		if (Replication.IsServer() && m_RICON_WireAckTransport && controlSeq > 0 && controlSeq < int.MAX
			&& m_RICON_WireAckTransport.ConfirmInstall(this, controlSeq, routeFields, profileId, route, firstSampleIndex, rfTimebaseId, wireVersion))
			stage = "ACK_CONFIRMED";
		if (wireVersion == 3) stage = "RF_V3_" + stage;
		RICON_ObserveMediaWireRoute(stage, route, controlSeq, firstSampleIndex, RICON_WireRouteFieldLength(routeFields));
	}

	protected int RICON_WireRouteFieldLength(array<int> routeFields)
	{
		if (!routeFields) return -1;
		return Math.Min(routeFields.Count(), RICON_MediaWireControlV1.ROUTE_FIELD_COUNT + 1);
	}

	protected void RICON_ObserveMediaWireRoute(string stage, RICON_MediaEgressRoute route, int sequence, int firstSampleIndex, int length)
	{
		if (!route || !route.m_Source)
		{
			RICON_OnMediaWireObservation(stage, 0, 0, 0, 0, 0, sequence, firstSampleIndex, length);
			return;
		}
		RICON_OnMediaWireObservation(stage, route.m_Source.m_iSessionEpoch, route.m_Source.m_iStreamId, route.m_iRouteId,
			route.m_iRouteGeneration, route.m_iPolicyRevision, sequence, firstSampleIndex, length);
	}

	//! Test addons may observe only bounded scalar metadata. Keep overrides read-only.
	protected void RICON_OnMediaWireObservation(string stage, int epoch, int streamId, int routeId,
		int routeGeneration, int policyRevision, int sequence, int firstSampleIndex, int length)
	{
	}

	protected bool RICON_IsCurrentWireReceiver()
	{
		if (!m_RICON_WireReceiver) return false;
		if (!RICON_IsLocalWireOwner() || !m_RICON_WireWorld || GetGame().GetWorld() != m_RICON_WireWorld
			|| m_RICON_WireWorld.IsEditMode() || !m_RICON_WireEntity || m_RICON_WireEntity.IsDeleted()
			|| m_RICON_WireEntity.GetWorld() != m_RICON_WireWorld
			|| GetControlledEntity() != m_RICON_WireEntity || GetPlayerId() != m_iRICON_WirePlayer)
		{
			RICON_CloseMediaWireReceiver();
			return false;
		}
		return m_RICON_WireReceiver.IsEndpoint(m_iRICON_WireEpoch, m_iRICON_WirePlayer, m_iRICON_WireConnection,
			m_iRICON_WireGeneration, m_iRICON_WireEntityId);
	}

	protected bool RICON_IsLocalWireOwner()
	{
		if (Replication.IsServer() || !Replication.IsClient() || RplSession.Mode() != RplMode.Client
			|| !GetGame() || GetGame().GetPlayerController() != this) return false;
		RplId item = Replication.FindItemId(this);
		if (!item.IsValid()) return false;
		RplNode node = Replication.FindNode(item);
		return node && node.IsOwner();
	}

	protected void RICON_CloseMediaWireReceiver()
	{
		RICON_DropPendingGameTone();
		if (m_RICON_GameToneSlot) m_RICON_GameToneSlot.Close();
		if (m_RICON_GameToneWave) m_RICON_GameToneWave.Stop(System.GetTickCount());
		m_RICON_WireReceiver.Close();
		m_RICON_WireReceiver = null;
		m_RICON_WireEntity = null;
	}
}
