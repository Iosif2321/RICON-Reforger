//! TOOL_ONLY. Данные проходят через RplRcver.Owner реальных контроллеров в изолированной сессии.
class RICON_MeshBackendMpProbe : RICON_MeshBackendWorldProbe
{
	protected int m_iStopMs;

	void StartMultiplayer()
	{
		m_iStopMs = System.GetTickCount() + 95000;
		GetGame().GetCallqueue().CallLater(WaitABC, 250, false);
	}

	protected void WaitABC()
	{
		SCR_PlayerController a = SCR_PlayerController.RICON_MeshProbeController("A");
		SCR_PlayerController b = SCR_PlayerController.RICON_MeshProbeController("B");
		SCR_PlayerController c = SCR_PlayerController.RICON_MeshProbeController("C");
		if (!a || !b || !c)
		{
			if (System.GetTickCount() < m_iStopMs) GetGame().GetCallqueue().CallLater(WaitABC, 250, false);
			else { Check(false, "abc_registration_timeout"); Finish(); }
			return;
		}
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		if (!Check(comms && comms.GetOwner() && RplSession.Mode() == RplMode.Dedicated, "dedicated_current_world")) { Finish(); return; }
		m_World = comms.GetOwner().GetWorld();
		m_Manager = comms.RICON_GetMeshBackend();
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 120 0";
		m_A = SpawnMeshBeacon("0 0 0"); m_M = SpawnMeshBeacon("30 0 0", true);
		RICON_MeshNodeComponent secondRelay = SpawnMeshBeacon("60 0 0", true);
		m_B = SpawnMeshBeacon("90 0 0"); m_C = SpawnMeshBeacon("92 0 14");
		if (!Check(m_Manager && m_A && m_M && secondRelay && m_B && m_C, "real_mp_mesh_nodes_with_two_authorized_relays")) { Finish(); return; }
		m_AccessA = m_Manager.Bind(m_A, true, false, null, a);
		m_AccessC = m_Manager.Bind(m_C, true, false, null, c);
		if (!Check(m_AccessA && m_AccessC && m_Manager.Bind(m_B, false, true, null, b), "abc_bound_to_exact_engine_owners")) { Finish(); return; }
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 10, 2000, m_aData) == RICON_EMeshOffer.ACCEPTED, "offer_a_to_b_owner");
		Check(m_Manager.Offer(m_AccessA, m_C.ReadNodeId(), 10, 2000, m_aData) == RICON_EMeshOffer.INVALID, "reject_c_owner");
		Print("[RICON_MESH_MP] phase=WAIT_LATE_D");
		m_iStopMs = System.GetTickCount() + 60000;
		GetGame().GetCallqueue().CallLater(WaitD, 250, false);
	}

	protected void WaitD()
	{
		SCR_PlayerController d = SCR_PlayerController.RICON_MeshProbeController("D");
		if (!d)
		{
			if (System.GetTickCount() < m_iStopMs) GetGame().GetCallqueue().CallLater(WaitD, 250, false);
			else { Check(false, "late_d_registration_timeout"); Finish(); }
			return;
		}
		m_D = SpawnMeshBeacon("94 0 10");
		if (!Check(m_D && m_Manager.Bind(m_D, false, true, null, d), "late_d_bound_to_new_owner")) { Finish(); return; }
		Check(m_Manager.Offer(m_AccessA, m_D.ReadNodeId(), 11, 2000, m_aData) == RICON_EMeshOffer.ACCEPTED, "new_datagram_for_d_owner");
		GetGame().GetCallqueue().CallLater(PositiveC, 1000, false);
	}

	protected void PositiveC()
	{
		SCR_PlayerController c = SCR_PlayerController.RICON_MeshProbeController("C");
		if (!Check(c && m_Manager.Bind(m_C, false, true, null, c), "positive_control_c_owner_admitted")) { Finish(); return; }
		Check(!m_Manager.EndpointCurrent(m_AccessC) && m_Manager.Offer(m_AccessA, m_C.ReadNodeId(), 12, 2000, m_aData) == RICON_EMeshOffer.ACCEPTED,
			"old_c_binding_invalid_and_new_control_sent");
		GetGame().GetCallqueue().CallLater(Finish, 1000, false);
	}
}

modded class SCR_PlayerController
{
	protected static ref map<string, SCR_PlayerController> s_RICON_MeshProbeControllers = new map<string, SCR_PlayerController>();
	protected bool m_bRICON_MeshProbeListening, m_bRICON_MeshProbeClaimed;
	protected int m_iRICON_MeshProbeLastAsk, m_iRICON_MeshProbePackets, m_iRICON_MeshProbeBytes;
	protected string m_sRICON_MeshProbeRole;

	static SCR_PlayerController RICON_MeshProbeController(string role)
	{
		SCR_PlayerController controller = s_RICON_MeshProbeControllers.Get(role);
		if (controller && controller.GetControlledEntity() && !controller.GetControlledEntity().IsDeleted()) return controller;
		return null;
	}

	void RICON_MeshProbePoll()
	{
		if (m_bRICON_MeshProbeClaimed || !GetControlledEntity() || GetPlayerId() <= 0 || !GetRplIdentity().IsValid()) return;
		int nowMs = System.GetTickCount();
		if (nowMs - m_iRICON_MeshProbeLastAsk < 500) return;
		m_iRICON_MeshProbeLastAsk = nowMs;
		string role, token;
		if (!System.GetCLIParam("riconMeshRole", role) || role.Length() != 1 || !"ABCD".Contains(role)
			|| !System.GetCLIParam("riconMeshToken", token)) return;
		if (!m_bRICON_MeshProbeListening)
		{
			m_bRICON_MeshProbeListening = true;
			m_sRICON_MeshProbeRole = role;
			RICON_OnMeshDatagram().Insert(RICON_MeshProbeReceive);
			PrintFormat("[RICON_MESH_MP] listening=%1 player=%2", role, GetPlayerId());
		}
		Rpc(RpcAsk_RICON_MeshProbeClaim, role, token);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_MeshProbeClaim(string role, string token)
	{
		if (!System.IsCLIParam("riconMeshBackendMp") || !System.IsCLIParam("noBackend") || !System.IsCLIParam("noSound")
			|| RplSession.Mode() != RplMode.Dedicated || role.Length() != 1 || !"ABCD".Contains(role) || token.IsEmpty()) return;
		string expected;
		if (!System.GetCLIParam("riconMeshToken" + role, expected) || expected != token) return;
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		PlayerManager players = GetGame().GetPlayerManager();
		RplIdentity owner = GetRplIdentity();
		RplId item = Replication.FindItemId(this);
		if (!comms || !comms.HasRegisteredPlayerController(GetPlayerId()) || !players || players.GetPlayerController(GetPlayerId()) != this
			|| !GetControlledEntity() || !item.IsValid() || !owner.IsValid() || owner == RplIdentity.Local() || Replication.FindOwner(item) != owner) return;
		SCR_PlayerController claimed = s_RICON_MeshProbeControllers.Get(role);
		if (claimed && claimed != this) return;
		if (!claimed)
		{
			s_RICON_MeshProbeControllers.Set(role, this);
			PrintFormat("[RICON_MESH_MP] admitted=%1 player=%2", role, GetPlayerId());
		}
		Rpc(RpcDo_RICON_MeshProbeConfirm, role);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MeshProbeConfirm(string role)
	{
		if (m_sRICON_MeshProbeRole == role) m_bRICON_MeshProbeClaimed = true;
	}

	protected void RICON_MeshProbeReceive(int epoch, int source, int destination, int sequence, array<int> payload)
	{
		m_iRICON_MeshProbePackets++;
		m_iRICON_MeshProbeBytes += payload.Count();
		bool exact = payload.Count() == 5 && payload[0] == 17 && payload[1] == 0 && payload[2] == 197 && payload[3] == 255 && payload[4] == 10;
		PrintFormat("[RICON_MESH_MP] receive=%1 seq=%2 exact=%3 packets=%4 bytes=%5 epoch=%6 source=%7 destination=%8",
			m_sRICON_MeshProbeRole, sequence, exact, m_iRICON_MeshProbePackets, m_iRICON_MeshProbeBytes, epoch, source, destination);
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_MeshBackendMpProbe m_RICON_MeshMp;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		if (started && !m_RICON_MeshMp && RplSession.Mode() == RplMode.Dedicated && System.IsCLIParam("noBackend")
			&& System.IsCLIParam("noSound") && System.IsCLIParam("riconMeshBackendMp"))
		{
			m_RICON_MeshMp = new RICON_MeshBackendMpProbe();
			GetCallqueue().CallLater(m_RICON_MeshMp.StartMultiplayer, 1500, false);
		}
		return started;
	}

	override void OnUpdate(BaseWorld world, float timeslice)
	{
		super.OnUpdate(world, timeslice);
		if (!System.IsCLIParam("riconMeshRole") || !System.IsCLIParam("noBackend") || !System.IsCLIParam("noSound")
			|| !world || world != GetWorld() || RplSession.Mode() != RplMode.Client || !GetGameStarted()) return;
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetPlayerController());
		if (controller) controller.RICON_MeshProbePoll();
	}
}
