class RICON_ScenarioSatellitePairComponentClass : ScriptComponentClass {}

class RICON_SatelliteCheckReceiver : RICON_GameMeshSink
{
	string m_sLastReceipt;
	ref RICON_GameMeshEndpoint m_Endpoint;

	override void Receive(RICON_MeshDelivery delivery)
	{
		if (!delivery || delivery.m_aPayload.Count() != 4 || delivery.m_aPayload[0] != 68 || delivery.m_aPayload[1] != 84
			|| delivery.m_aPayload[2] != 67 || delivery.m_aPayload[3] != 83) return;
		string route = "радиосеть";
		if (delivery.m_aEdgeKeys.Count() == 1 && delivery.m_aEdgeKeys[0].Contains("/terminal.")) route = "DTCS";
		m_sLastReceipt = string.Format("Получена посылка %1 · %2 · 4 байта", delivery.m_iSequence, route);
	}

	bool BindTo(RICON_GameMeshManager manager, RICON_MeshNodeComponent node)
	{
		if (manager.EndpointCurrent(m_Endpoint)) return m_Endpoint.m_Node == node;
		m_Endpoint = manager.Bind(node, true, true, this, null, false);
		return m_Endpoint != null;
	}
}

//! Сценарная двусторонняя служба для двух именованных терминалов. Условия задаёт автор мира.
class RICON_ScenarioSatellitePairComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Имя первой станции в мире")]
	protected string m_sFirst;
	[Attribute("", UIWidgets.EditBox, "Имя второй станции в мире")]
	protected string m_sSecond;
	protected ref RICON_SatelliteLink m_Forward = new RICON_SatelliteLink();
	protected ref RICON_SatelliteLink m_Return = new RICON_SatelliteLink();
	protected ref RICON_SatelliteTrack m_Track;
	protected ref RICON_RfDeviceTypeProfile m_Profile;
	protected static ref array<RICON_ScenarioSatellitePairComponent> s_Pairs = {};
	protected ref RICON_SatelliteCheckReceiver m_FirstReceiver = new RICON_SatelliteCheckReceiver();
	protected ref RICON_SatelliteCheckReceiver m_SecondReceiver = new RICON_SatelliteCheckReceiver();
	protected int m_iSequence;
	protected RICON_GameMeshManager m_BoundManager;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!owner || !owner.GetWorld() || owner.GetWorld().IsEditMode() || !Replication.IsServer()
			|| m_sFirst.IsEmpty() || m_sSecond.IsEmpty() || m_sFirst == m_sSecond) return;
		// В Radio Training работает условная служба над точкой, выбранной редактором сценария.
		m_Track = new RICON_SatelliteTrack();
		m_Track.m_iId = 1;
		m_Track.m_iRevision = 1;
		m_Track.m_eMode = RICON_ESatelliteMode.NARROWBAND;
		m_Track.m_vReference = owner.GetOrigin();
		m_Track.m_fAltitudeM = 1000000;
		m_Track.m_fUplinkBps = 16000;
		m_Track.m_fDownlinkBps = 16000;
		m_Track.m_fUplinkMarginDb = 10;
		m_Track.m_fDownlinkMarginDb = 10;
		m_Profile = new RICON_RfDeviceTypeProfile();
		m_Profile.m_sTypeId = "training.satellite";
		m_Profile.m_eMedium = RICON_EInformationMedium.RADIO;
		m_Profile.m_fMaxRateBps = m_Track.m_fUplinkBps;
		m_Profile.m_fMaxReachM = 2000000;
		s_Pairs.Insert(this);
		GetGame().GetCallqueue().CallLater(Refresh, 1000, true);
	}

	static void Panel(IEntity radio, array<string> lines, array<int> commands, array<string> labels, array<string> arguments)
	{
		foreach (RICON_ScenarioSatellitePairComponent pair : s_Pairs)
		{
			string peer = pair.PeerName(radio);
			if (peer.IsEmpty()) continue;
			string receipt = pair.m_FirstReceiver.m_sLastReceipt;
			if (peer == pair.m_sFirst) receipt = pair.m_SecondReceiver.m_sLastReceipt;
			if (!receipt.IsEmpty()) lines.Insert(receipt);
			RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.SATELLITE_CHECK,
				"Проверить связь с " + peer, peer);
		}
	}

	protected string PeerName(IEntity radio)
	{
		if (!radio || radio.GetWorld() != GetOwner().GetWorld()) return "";
		string name = radio.GetName();
		if (name != m_sFirst && name != m_sSecond) return "";
		if (radio.GetWorld().FindEntityByName(name) != radio) return "";
		if (name == m_sFirst) return m_sSecond;
		return m_sFirst;
	}

	static string SendCheck(IEntity radio, string peer)
	{
		if (!peer.IsEmpty())
			foreach (RICON_ScenarioSatellitePairComponent pair : s_Pairs)
				if (pair.PeerName(radio) == peer) return pair.Send(radio, peer);
		return RICON_InfrastructurePanel.REFUSED;
	}

	protected string Send(IEntity radio, string peer)
	{
		if (!PublishPair()) return "Спутниковая служба недоступна";
		IEntity other = radio.GetWorld().FindEntityByName(peer);
		RICON_GameMeshManager manager = RICON_InfrastructurePanel.MeshManager();
		if (!other || !manager || m_iSequence == int.MAX) return RICON_InfrastructurePanel.REFUSED;
		m_BoundManager = manager;
		RICON_MeshNodeComponent tx = RICON_MeshNodeComponent.Cast(radio.FindComponent(RICON_MeshNodeComponent));
		RICON_MeshNodeComponent rx = RICON_MeshNodeComponent.Cast(other.FindComponent(RICON_MeshNodeComponent));
		RICON_SatelliteCheckReceiver source = m_FirstReceiver, dest = m_SecondReceiver;
		if (peer == m_sFirst) { source = m_SecondReceiver; dest = m_FirstReceiver; }
		if (!source.BindTo(manager, tx) || !dest.BindTo(manager, rx)) return "Терминал занят другой службой";
		array<int> payload = {68, 84, 67, 83};
		m_iSequence++;
		if (manager.Offer(source.m_Endpoint, rx.ReadNodeId(), m_iSequence, 1000, payload) != RICON_EMeshOffer.ACCEPTED)
			return RICON_InfrastructurePanel.REFUSED;
		return string.Format("Посылка %1 поставлена в очередь", m_iSequence);
	}

	protected RICON_SatelliteTerminal ReadTerminal(RICON_MeshNodeComponent node)
	{
		if (!node || !node.IsPowered()) return null;
		IEntity radio = node.GetOwner();
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(radio.FindComponent(RICON_RadioRackComponent));
		if (!rack) return null;
		int revision = rack.Revision("mission");
		if (!rack.SatelliteTerminalModule("mission", revision)) return null;
		RICON_SatelliteTerminal terminal = new RICON_SatelliteTerminal();
		terminal.m_vPosition = radio.GetOrigin();
		terminal.m_bMobility = true;
		terminal.m_Port = new RICON_TransportPort();
		terminal.m_Port.m_iNode = node.ReadNodeId();
		terminal.m_Port.m_iPort = 1;
		terminal.m_Port.m_iRevision = revision;
		terminal.m_Port.m_sConnector = "satellite";
		terminal.m_Port.m_fRateBps = m_Profile.m_fMaxRateBps;
		terminal.m_Port.m_Profile = m_Profile;
		return terminal;
	}

	protected void Refresh()
	{
		PublishPair();
	}

	protected bool PublishPair()
	{
		IEntity first = GetOwner().GetWorld().FindEntityByName(m_sFirst);
		IEntity second = GetOwner().GetWorld().FindEntityByName(m_sSecond);
		if (!first || !second || first == second) return false;
		RICON_MeshNodeComponent a = RICON_MeshNodeComponent.Cast(first.FindComponent(RICON_MeshNodeComponent));
		RICON_MeshNodeComponent b = RICON_MeshNodeComponent.Cast(second.FindComponent(RICON_MeshNodeComponent));
		RICON_SatelliteTerminal tx = ReadTerminal(a), rx = ReadTerminal(b);
		if (!tx || !rx) return false;
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		if (!comms) return false;
		RICON_GameMeshManager manager = comms.RICON_GetMeshBackend();
		if (!manager) return false;
		RICON_SatelliteObservation obs = new RICON_SatelliteObservation();
		obs.m_Track = m_Track;
		array<ref RICON_SatelliteObservation> sky = {obs};
		int now = System.GetTickCount();
		bool forward = manager.UpdateSatelliteTerminals(a, b, "mission", tx.m_Port.m_iRevision, rx.m_Port.m_iRevision, m_Forward.Step(tx, rx, sky, now), 1500);
		bool backward = manager.UpdateSatelliteTerminals(b, a, "mission", rx.m_Port.m_iRevision, tx.m_Port.m_iRevision, m_Return.Step(rx, tx, sky, now), 1500);
		return forward && backward;
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(Refresh);
		s_Pairs.RemoveItem(this);
		if (m_BoundManager)
		{
			m_BoundManager.Unbind(m_FirstReceiver.m_Endpoint);
			m_BoundManager.Unbind(m_SecondReceiver.m_Endpoint);
		}
		m_FirstReceiver.m_Endpoint = null;
		m_SecondReceiver.m_Endpoint = null;
		super.OnDelete(owner);
	}
}
