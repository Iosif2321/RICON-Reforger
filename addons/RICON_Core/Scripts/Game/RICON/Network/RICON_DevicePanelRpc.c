enum RICON_EDevicePanelRadioOperation
{
	READ,
	SELECT,
	PROGRAM
}

enum RICON_EDevicePanelRadioResult
{
	OK,
	DENIED,
	UNAVAILABLE,
	STALE,
	REJECTED
}

class RICON_DevicePanelRadioState : RICON_RadioPanelSnapshot
{
	RplId m_RadioId;
	int m_iRequestId, m_iOrdinal, m_iBank, m_iChannel;
	RICON_EDevicePanelRadioResult m_eResult;

	array<int> Encode()
	{
		int flags;
		if (m_bPowered) flags |= 1;
		if (m_bWritable) flags |= 2;
		if (m_bCellValid) flags |= 4;
		if (m_bSelectable) flags |= 8;
		array<int> fields = {m_iRequestId, m_eResult, m_iOrdinal, m_iBank, m_iChannel, m_iRevision, m_iBanks, m_iChannelsPerBank,
			m_iTransceivers, m_iFrequencyKHz, m_iTunedKHz, m_iMinKHz, m_iMaxKHz, m_iStepKHz, flags};
		return fields;
	}

	static RICON_DevicePanelRadioState Decode(RplId radioId, array<int> fields)
	{
		if (!fields || fields.Count() != 15 || fields[0] <= 0 || fields[1] < RICON_EDevicePanelRadioResult.OK
			|| fields[1] > RICON_EDevicePanelRadioResult.REJECTED) return null;
		RICON_DevicePanelRadioState state = new RICON_DevicePanelRadioState();
		state.m_RadioId = radioId;
		state.m_iRequestId = fields[0];
		state.m_eResult = fields[1];
		state.m_iOrdinal = fields[2];
		state.m_iBank = fields[3];
		state.m_iChannel = fields[4];
		state.m_iRevision = fields[5];
		state.m_iBanks = fields[6];
		state.m_iChannelsPerBank = fields[7];
		state.m_iTransceivers = fields[8];
		state.m_iFrequencyKHz = fields[9];
		state.m_iTunedKHz = fields[10];
		state.m_iMinKHz = fields[11];
		state.m_iMaxKHz = fields[12];
		state.m_iStepKHz = fields[13];
		state.m_bPowered = (fields[14] & 1) != 0;
		state.m_bWritable = (fields[14] & 2) != 0;
		state.m_bCellValid = (fields[14] & 4) != 0;
		state.m_bSelectable = (fields[14] & 8) != 0;
		return state;
	}
}

class RICON_DevicePanelAuthority
{
	static RplId EntityId(IEntity entity)
	{
		if (!entity || entity.IsDeleted()) return RplId.Invalid();
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!rpl || !rpl.Id().IsValid() || Replication.FindItem(rpl.Id()) != rpl) return RplId.Invalid();
		return rpl.Id();
	}

	static IEntity ResolveEntity(RplId id)
	{
		if (!id.IsValid()) return null;
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(id));
		if (!rpl) return null;
		IEntity entity = rpl.GetEntity();
		if (!entity || entity.IsDeleted() || entity.FindComponent(RplComponent) != rpl) return null;
		return entity;
	}

	static IEntity CurrentActor(SCR_PlayerController controller)
	{
		if (!Replication.IsServer() || !controller || !GetGame()) return null;
		ChimeraCharacter actor = ChimeraCharacter.Cast(controller.GetControlledEntity());
		if (!actor || actor.IsDeleted() || !actor.GetWorld() || actor.GetWorld().IsEditMode()
			|| actor.GetWorld() != GetGame().GetWorld() || !actor.GetCharacterController()
			|| actor.GetCharacterController().GetLifeState() != ECharacterLifeState.ALIVE) return null;
		if (RplSession.Mode() == RplMode.None && GetGame().GetPlayerController() == controller) return actor;
		PlayerManager players = GetGame().GetPlayerManager();
		int playerId = controller.GetPlayerId();
		if (playerId <= 0 || !players || players.GetPlayerController(playerId) != controller
			|| players.GetPlayerControlledEntity(playerId) != actor) return null;
		return actor;
	}

	static IEntity ResolveActor(SCR_PlayerController controller, RplId actorId)
	{
		IEntity actor = CurrentActor(controller);
		if (!actor || ResolveEntity(actorId) != actor) return null;
		return actor;
	}
}

modded class SCR_PlayerController
{
	protected ref ScriptInvoker m_RICON_DevicePanelRadioReplies = new ScriptInvoker();
	protected int m_iRICON_DevicePanelRadioRequest, m_iRICON_DevicePanelRadioServerRequest;
	protected IEntity m_RICON_DevicePanelRadioLocalActor, m_RICON_DevicePanelRadioLocalTarget;
	protected IEntity m_RICON_DevicePanelRadioServerActor, m_RICON_DevicePanelRadioServerTarget;
	protected ref RICON_DevicePanelRadioState m_RICON_DevicePanelRadioServerState;

	ScriptInvoker RICON_OnDevicePanelRadio() { return m_RICON_DevicePanelRadioReplies; }

	int RICON_RequestDevicePanelRadio(IEntity radio, int ordinal, int bank, int channel,
		int operation = RICON_EDevicePanelRadioOperation.READ, int revision = 0, int frequencyKHz = 0)
	{
		if (!GetGame() || GetGame().GetPlayerController() != this || !radio || radio.IsDeleted()
			|| m_iRICON_DevicePanelRadioRequest == int.MAX) return 0;
		IEntity actor = GetControlledEntity();
		if (!actor || actor.IsDeleted() || actor.GetWorld() != radio.GetWorld()) return 0;
		RplId actorId = RICON_DevicePanelAuthority.EntityId(actor);
		RplId radioId = RICON_DevicePanelAuthority.EntityId(radio);
		if (!Replication.IsServer() && (!actorId.IsValid() || !radioId.IsValid())) return 0;
		m_iRICON_DevicePanelRadioRequest++;
		int requestId = m_iRICON_DevicePanelRadioRequest;
		array<int> request = {requestId, operation, ordinal, bank, channel, revision, frequencyKHz};
		m_RICON_DevicePanelRadioLocalActor = actor;
		m_RICON_DevicePanelRadioLocalTarget = radio;
		// Даже у локального хоста ответ приходит после установки requestId в панели.
		if (Replication.IsServer()) GetGame().GetCallqueue().CallLater(RICON_ApplyLocalDevicePanelRadio, 1, false, actor, radio, request);
		else Rpc(RpcAsk_RICON_DevicePanelRadio, actorId, radioId, request);
		return requestId;
	}

	protected void RICON_ApplyLocalDevicePanelRadio(IEntity actor, IEntity radio, array<int> request)
	{
		if (!GetGame() || GetGame().GetPlayerController() != this || actor != RICON_DevicePanelAuthority.CurrentActor(this)) return;
		RICON_DevicePanelRadioState state = RICON_ApplyDevicePanelRadio(actor, radio, request);
		if (state) RICON_DeliverDevicePanelRadio(actor, radio, RICON_DevicePanelRadioState.Decode(state.m_RadioId, state.Encode()));
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_DevicePanelRadio(RplId actorId, RplId radioId, array<int> request)
	{
		if (!Replication.IsServer()) return;
		IEntity actor = RICON_DevicePanelAuthority.ResolveActor(this, actorId);
		IEntity radio = RICON_DevicePanelAuthority.ResolveEntity(radioId);
		RICON_DevicePanelRadioState state = RICON_ApplyDevicePanelRadio(actor, radio, request);
		if (state) Rpc(RpcDo_RICON_DevicePanelRadio, actorId, radioId, state.Encode());
	}

	protected RICON_DevicePanelRadioState RICON_ApplyDevicePanelRadio(IEntity actor, IEntity radio, array<int> request)
	{
		if (!Replication.IsServer() || !request || request.Count() != 7 || request[0] <= m_iRICON_DevicePanelRadioServerRequest) return null;
		m_iRICON_DevicePanelRadioServerRequest = request[0];
		RICON_DevicePanelRadioState state = new RICON_DevicePanelRadioState();
		state.m_RadioId = RICON_DevicePanelAuthority.EntityId(radio);
		state.m_iRequestId = request[0];
		state.m_iOrdinal = request[2];
		state.m_iBank = request[3];
		state.m_iChannel = request[4];
		state.m_eResult = RICON_EDevicePanelRadioResult.DENIED;
		if (!actor || !radio || radio.IsDeleted() || actor.GetWorld() != radio.GetWorld()) return state;
		RICON_GameRadioEquipmentComponent equipment = RICON_GameRadioEquipmentComponent.Cast(radio.FindComponent(RICON_GameRadioEquipmentComponent));
		if (!equipment || !equipment.ReadChannelMemoryPanel(actor, state.m_iOrdinal, state.m_iBank, state.m_iChannel, state)) return state;
		state.m_eResult = RICON_EDevicePanelRadioResult.UNAVAILABLE;
		if (state.m_iRevision <= 0) return state;
		state.m_eResult = RICON_EDevicePanelRadioResult.REJECTED;
		if (state.m_iOrdinal < 0 || state.m_iOrdinal >= state.m_iTransceivers || !state.m_bCellValid) return state;

		int operation = request[1], revision = request[5];
		if (operation == RICON_EDevicePanelRadioOperation.READ)
			state.m_eResult = RICON_EDevicePanelRadioResult.OK;
		else if (operation == RICON_EDevicePanelRadioOperation.SELECT || operation == RICON_EDevicePanelRadioOperation.PROGRAM)
		{
			if (!RICON_MatchesDevicePanelRadioRead(actor, radio, state, revision))
				state.m_eResult = RICON_EDevicePanelRadioResult.STALE;
			else
			{
				bool applied;
				if (operation == RICON_EDevicePanelRadioOperation.SELECT)
					applied = equipment.SelectChannelMemory(actor, revision, state.m_iBank, state.m_iChannel, state.m_iOrdinal);
				else applied = equipment.ProgramChannelMemory(actor, revision, state.m_iBank, state.m_iChannel, state.m_iOrdinal, request[6]);
				if (applied)
				{
					state.m_eResult = RICON_EDevicePanelRadioResult.OK;
					if (!equipment.ReadChannelMemoryPanel(actor, state.m_iOrdinal, state.m_iBank, state.m_iChannel, state)) return null;
				}
			}
		}

		m_RICON_DevicePanelRadioServerState = state;
		m_RICON_DevicePanelRadioServerActor = actor;
		m_RICON_DevicePanelRadioServerTarget = radio;
		return state;
	}

	protected bool RICON_MatchesDevicePanelRadioRead(IEntity actor, IEntity radio, RICON_DevicePanelRadioState current, int revision)
	{
		RICON_DevicePanelRadioState previous = m_RICON_DevicePanelRadioServerState;
		return actor == m_RICON_DevicePanelRadioServerActor && radio == m_RICON_DevicePanelRadioServerTarget && previous
			&& current.m_iRevision == revision && previous.m_iRevision == revision && current.m_iTunedKHz == previous.m_iTunedKHz
			&& current.m_iOrdinal == previous.m_iOrdinal && current.m_iBank == previous.m_iBank && current.m_iChannel == previous.m_iChannel;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_DevicePanelRadio(RplId actorId, RplId radioId, array<int> fields)
	{
		RICON_DeliverDevicePanelRadio(RICON_DevicePanelAuthority.ResolveEntity(actorId), RICON_DevicePanelAuthority.ResolveEntity(radioId),
			RICON_DevicePanelRadioState.Decode(radioId, fields));
	}

	protected void RICON_DeliverDevicePanelRadio(IEntity actor, IEntity radio, RICON_DevicePanelRadioState state)
	{
		if (!state || state.m_iRequestId != m_iRICON_DevicePanelRadioRequest || !GetGame()
			|| GetGame().GetPlayerController() != this || !actor || actor != GetControlledEntity()
			|| actor != m_RICON_DevicePanelRadioLocalActor || !radio || radio != m_RICON_DevicePanelRadioLocalTarget) return;
		m_RICON_DevicePanelRadioReplies.Invoke(state);
	}
}
