enum RICON_EMessageCommand
{
	CHAT,
	SYSTEM,
	LANGUAGE,
	CW,
	RTTY,
	INVALID_COMMAND,
	UNKNOWN_COMMAND
}

class RICON_MessageInput
{
	static const int MAX_BYTES = 240;
	RICON_EMessageCommand m_eIntent;
	string m_sArgument;

	static RICON_MessageInput Parse(string raw, bool systemChannel = false)
	{
		RICON_MessageInput result = new RICON_MessageInput();
		if (systemChannel) { result.m_eIntent = RICON_EMessageCommand.SYSTEM; result.m_sArgument = raw; return result; }
		string line = raw.Trim();
		result.m_eIntent = RICON_EMessageCommand.INVALID_COMMAND;
		if (line.IsEmpty() || raw.Length() > MAX_BYTES) return result;
		if (line.Get(0) != "/") { result.m_eIntent = RICON_EMessageCommand.CHAT; result.m_sArgument = raw; return result; }
		line.Replace("\t", " ");
		int split = line.IndexOf(" ");
		string command = line, argument;
		if (split > 0) { command = line.Substring(0, split); argument = line.Substring(split + 1, line.Length() - split - 1).Trim(); }
		command.ToLower();
		if (command != "/lang" && command != "/cw" && command != "/rtty") { result.m_eIntent = RICON_EMessageCommand.UNKNOWN_COMMAND; return result; }
		if (argument.IsEmpty()) return result;
		if (command == "/lang")
		{
			argument = RICON_LanguageProfile.NormalizeLang(argument);
			if (argument.Length() > 16) return result;
			for (int i = 0; i < argument.Length(); i++)
				if (!"abcdefghijklmnopqrstuvwxyz0123456789-".Contains(argument.Get(i))) return result;
			result.m_eIntent = RICON_EMessageCommand.LANGUAGE;
		}
		else
		{
			argument.ToUpper();
			if (command == "/cw")
			{
				if (RICON_MorseCodec.Decode(RICON_MorseCodec.Encode(argument)) != argument) return result;
				result.m_eIntent = RICON_EMessageCommand.CW;
			}
			else
			{
				if (RICON_RttyBaudotCodec.Decode(RICON_RttyBaudotCodec.Encode(argument)) != argument) return result;
				result.m_eIntent = RICON_EMessageCommand.RTTY;
			}
		}
		result.m_sArgument = argument;
		return result;
	}
}

enum RICON_EMessageAccess
{
	OPEN = 1,
	KEYED,
	RESTRICTED
}

class RICON_MessageMember
{
	int m_iGeneration, m_iRevision, m_iJoinedMs, m_iLastChangeMs;
	bool m_bTransmit, m_bReceive, m_bOperator;
	string m_sKey;
	ref RICON_LanguageProfile m_Language;
}

//! Экземпляр принадлежит одному игровому каналу. Ключи — непрозрачные сценарные значения.
class RICON_MessagePolicy
{
	static const int CONTRACT_VERSION = 1;
	protected RICON_EMessageAccess m_eAccess;
	protected int m_iKeyRevision = 1;
	protected string m_sCurrentKey;
	protected ref map<int, ref RICON_MessageMember> m_Members = new map<int, ref RICON_MessageMember>();

	void RICON_MessagePolicy(RICON_EMessageAccess access = RICON_EMessageAccess.OPEN, string key = "")
	{
		m_eAccess = access;
		m_sCurrentKey = key;
	}

	bool Publish(int id, int generation, int revision, int nowMs, RICON_LanguageProfile language,
		bool transmit, bool receive, bool operatorAllowed, string key)
	{
		if (id <= 0 || generation <= 0 || revision <= 0 || nowMs < 0 || !language || !language.CanSpeak(language.GetActiveLanguage())) return false;
		RICON_MessageMember previous = m_Members.Get(id);
		if (previous && (generation < previous.m_iGeneration || nowMs < previous.m_iLastChangeMs
			|| (generation == previous.m_iGeneration && revision <= previous.m_iRevision))) return false;
		RICON_MessageMember member = new RICON_MessageMember();
		member.m_iGeneration = generation;
		member.m_iRevision = revision;
		member.m_iJoinedMs = nowMs;
		member.m_iLastChangeMs = nowMs;
		member.m_bTransmit = transmit;
		member.m_bReceive = receive;
		member.m_bOperator = operatorAllowed;
		member.m_sKey = key;
		member.m_Language = new RICON_LanguageProfile(language.m_sSpokenCsv, language.m_sUnderstoodCsv, language.GetActiveLanguage());
		m_Members.Set(id, member);
		return true;
	}

	bool ChangeLanguage(int id, int generation, int expectedRevision, int nowMs, string spoken)
	{
		RICON_MessageMember member = Operator(id, generation, expectedRevision, nowMs);
		if (!member || !member.m_Language.SetActiveLanguage(spoken)) return false;
		member.m_iRevision++;
		member.m_iLastChangeMs = nowMs;
		return true;
	}

	bool Zeroize(int id, int generation, int expectedRevision, int nowMs)
	{
		RICON_MessageMember member = Operator(id, generation, expectedRevision, nowMs);
		if (!member) return false;
		member.m_sKey = "";
		member.m_iRevision++;
		member.m_iLastChangeMs = nowMs;
		return true;
	}

	bool RotateKey(int id, int generation, int expectedRevision, int expectedKeyRevision, int nowMs, string key)
	{
		RICON_MessageMember member = Operator(id, generation, expectedRevision, nowMs);
		if (!member || m_eAccess != RICON_EMessageAccess.KEYED || key.IsEmpty() || key == m_sCurrentKey
			|| expectedKeyRevision != m_iKeyRevision || m_iKeyRevision == int.MAX) return false;
		m_sCurrentKey = key;
		m_iKeyRevision++;
		member.m_iRevision++;
		member.m_iLastChangeMs = nowMs;
		return true;
	}

	protected RICON_MessageMember Operator(int id, int generation, int revision, int nowMs)
	{
		RICON_MessageMember member = m_Members.Get(id);
		if (!member || member.m_iGeneration != generation || member.m_iRevision != revision || revision == int.MAX
			|| !member.m_bOperator || nowMs < member.m_iLastChangeMs) return null;
		return member;
	}

	bool IsCurrent(int source, int sg, int sr, int destination, int dg, int dr, int keyRevision, int createdMs, int nowMs)
	{
		if (m_eAccess < RICON_EMessageAccess.OPEN || m_eAccess > RICON_EMessageAccess.RESTRICTED
			|| source == destination || keyRevision != m_iKeyRevision || nowMs < createdMs) return false;
		RICON_MessageMember tx = m_Members.Get(source), rx = m_Members.Get(destination);
		if (!tx || !rx || !tx.m_bTransmit || !rx.m_bReceive || tx.m_iGeneration != sg || rx.m_iGeneration != dg
			|| tx.m_iRevision != sr || rx.m_iRevision != dr || tx.m_iJoinedMs > createdMs || rx.m_iJoinedMs > createdMs
			|| tx.m_iLastChangeMs > createdMs || rx.m_iLastChangeMs > createdMs) return false;
		return m_eAccess != RICON_EMessageAccess.KEYED || (!m_sCurrentKey.IsEmpty() && tx.m_sKey == m_sCurrentKey && rx.m_sKey == m_sCurrentKey);
	}

	RICON_EMeshOffer OfferText(RICON_MeshDeliveryQueue queue, int source, int sg, int destination, int dg,
		int sequence, int createdMs, int deadlineMs, string text, bool permitPlaceholder = true)
	{
		if (!queue || RICON_MessageInput.Parse(text).m_eIntent != RICON_EMessageCommand.CHAT) return RICON_EMeshOffer.INVALID;
		RICON_MessageMember tx = m_Members.Get(source), rx = m_Members.Get(destination);
		if (!tx || !rx || !IsCurrent(source, sg, tx.m_iRevision, destination, dg, rx.m_iRevision, m_iKeyRevision, createdMs, queue.NowMs()))
			return RICON_EMeshOffer.INVALID;
		if (!rx.m_Language.CanUnderstand(tx.m_Language.GetActiveLanguage()))
		{
			if (!permitPlaceholder) return RICON_EMeshOffer.INVALID;
			text = "[unintelligible]";
		}
		array<int> bytes = {};
		for (int i = 0; i < text.Length(); i++) bytes.Insert(text.ToAscii(i) & 255);
		RICON_MessagePacketGuard guard = new RICON_MessagePacketGuard(this, source, sg, tx.m_iRevision, destination, dg, rx.m_iRevision, m_iKeyRevision, createdMs);
		return queue.Offer(source, sg, destination, dg, sequence, deadlineMs, bytes, guard);
	}
}

class RICON_MessagePacketGuard : RICON_MeshPacketGuard
{
	protected ref RICON_MessagePolicy m_Policy;
	protected int m_iSource, m_iSourceGeneration, m_iSourceRevision, m_iDestination, m_iDestinationGeneration, m_iDestinationRevision, m_iKeyRevision, m_iCreatedMs;

	void RICON_MessagePacketGuard(RICON_MessagePolicy policy, int source, int sg, int sr, int destination, int dg, int dr, int keyRevision, int createdMs)
	{
		m_Policy = policy;
		m_iSource = source; m_iSourceGeneration = sg; m_iSourceRevision = sr;
		m_iDestination = destination; m_iDestinationGeneration = dg; m_iDestinationRevision = dr;
		m_iKeyRevision = keyRevision; m_iCreatedMs = createdMs;
	}

	override bool Permits(int source, int sourceGeneration, int destination, int destinationGeneration, int nowMs)
	{
		return m_Policy && source == m_iSource && sourceGeneration == m_iSourceGeneration && destination == m_iDestination
			&& destinationGeneration == m_iDestinationGeneration && m_Policy.IsCurrent(source, sourceGeneration, m_iSourceRevision,
				destination, destinationGeneration, m_iDestinationRevision, m_iKeyRevision, m_iCreatedMs, nowMs);
	}
}
