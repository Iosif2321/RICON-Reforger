class RICON_AtlasPort
{
	string m_Key, m_Label, m_Type, m_Proof;
	ref array<string> m_Choices = {}, m_Blocked = {}, m_RF2 = {};

	array<string> Choices(string branch)
	{
		if (branch == "RF2" && !m_RF2.IsEmpty()) return m_RF2;
		return m_Choices;
	}
}

class RICON_AtlasType
{
	string m_Id, m_Name, m_Group, m_Body;
	ref array<int> m_Ports;
}

[BaseContainerProps()]
class RICON_AtlasCatalog
{
	static const ResourceName CONFIG = "{DC842609DFA41C23}Configs/RICON/EquipmentAtlas.conf";
	[Attribute()] ref array<string> m_aGroups;
	[Attribute()] ref array<string> m_aPortRows;
	[Attribute()] ref array<string> m_aItemRows;
	[Attribute()] ref array<string> m_aVariants;
	protected static ref RICON_AtlasCatalog s_Catalog;
	ref map<string,string> m_Groups = new map<string,string>();
	ref map<string,ref RICON_AtlasType> m_Items = new map<string,ref RICON_AtlasType>();
	ref array<ref RICON_AtlasPort> m_Ports = {};
	protected ref map<string,ref array<int>> m_Overrides = new map<string,ref array<int>>();

	static RICON_AtlasCatalog Get()
	{
		if (s_Catalog) return s_Catalog;
		Resource resource = BaseContainerTools.LoadContainer(CONFIG);
		if (!resource || !resource.IsValid()) return null;
		RICON_AtlasCatalog catalog = RICON_AtlasCatalog.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
		if (!catalog || !catalog.Build()) return null;
		s_Catalog = catalog;
		return catalog;
	}

	protected array<int> Indices(string text)
	{
		array<string> values = {};
		text.Split(",",values,true);
		array<int> result = {};
		foreach (string value : values) result.Insert(value.ToInt());
		return result;
	}

	protected bool Build()
	{
		array<string> cells = {};
		foreach (string group : m_aGroups)
		{
			cells.Clear(); group.Split("|",cells,false);
			m_Groups.Set(cells[0],cells[1]);
		}
		foreach (string row : m_aPortRows)
		{
			cells.Clear(); row.Split("|",cells,false); cells.Resize(7);
			RICON_AtlasPort port = new RICON_AtlasPort();
			port.m_Key = cells[0]; port.m_Label = cells[1]; port.m_Type = cells[2]; port.m_Proof = cells[6];
			cells[3].Split(",",port.m_Choices,true);
			cells[4].Split(",",port.m_Blocked,true);
			cells[5].Split(",",port.m_RF2,true);
			m_Ports.Insert(port);
		}
		foreach (string entry : m_aItemRows)
		{
			cells.Clear(); entry.Split("|",cells,false); cells.Resize(5);
			RICON_AtlasType item = new RICON_AtlasType();
			item.m_Id = cells[0]; item.m_Name = cells[1]; item.m_Group = cells[2]; item.m_Body = cells[3];
			item.m_Ports = Indices(cells[4]);
			m_Items.Set(item.m_Id,item);
		}
		foreach (string variant : m_aVariants)
		{
			cells.Clear(); variant.Split("|",cells,false); cells.Resize(3);
			m_Overrides.Set("station-"+cells[0]+"/"+cells[1],Indices(cells[2]));
		}
		return !m_Items.IsEmpty();
	}

	array<int> Ports(string station, RICON_AtlasType item)
	{
		array<int> variant = m_Overrides.Get(station+"/"+item.m_Id);
		if (variant) return variant;
		return item.m_Ports;
	}
}
