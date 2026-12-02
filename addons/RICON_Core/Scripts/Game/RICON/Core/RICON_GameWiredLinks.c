//! Именованные порты привязаны к конкретным экземплярам носителя и узла Mesh.
class RICON_GameWiredPort
{
	IEntity m_Host;
	RICON_MeshNodeComponent m_Node;
	string m_sName;
	int m_iCableAttachment;
	ref RICON_TransportPort m_Profile;

	static bool Owns(IEntity host, RICON_MeshNodeComponent node, BaseWorld world)
	{
		if (!host || host.IsDeleted() || host.GetWorld() != world || !node) return false;
		IEntity location = node.GetOwner();
		while (location && !location.IsDeleted() && location.GetWorld() == world)
		{
			if (location == host) return true;
			location = location.GetParent();
		}
		return false;
	}
}

enum RICON_EGameWiredLinkKind
{
	CABLE,
	SWITCH,
	ROUTER
}

class RICON_GameWiredLink
{
	RICON_EGameWiredLinkKind m_eKind;
	string m_sId, m_sForwardKey, m_sReverseKey;
	int m_iRevision;
	bool m_bEnabled = true, m_bBidirectional, m_bUsesCableEntity;
	IEntity m_CableEntity;
	ref RICON_GameWiredPort m_From, m_To;
	ref RICON_CablePath m_Path;
	float m_fDelayMs;
	ref RICON_GameWiredLink m_IngressCable, m_EgressCable;
	ref RICON_TransportGateway m_Policy;
	int m_iOrigin, m_iOriginGeneration, m_iRecipient, m_iRecipientGeneration;

	bool MatchesFlow()
	{
		return m_Policy && m_Policy.Permitted() && m_Policy.m_iOrigin == m_iOrigin
			&& m_Policy.m_iOriginGeneration == m_iOriginGeneration && m_Policy.m_iRecipient == m_iRecipient
			&& m_Policy.m_iRecipientGeneration == m_iRecipientGeneration;
	}
}
