class EWC_PropertyOwnerRequest : EWC_EntityGetRequest
{
	string path;

	void EWC_PropertyOwnerRequest()
	{
		RegV("path");
	}
}

class EWC_PropertyRequest : EWC_PropertyOwnerRequest
{
	string key;

	void EWC_PropertyRequest()
	{
		RegV("key");
	}
}

// The editor writes through top and entries. Reads inspect the same member on owner.
class EWC_PropertyAddress
{
	BaseContainer top;
	BaseContainer owner;
	bool nested;
	bool inheritedOwner;
	ref array<ref ContainerIdPathEntry> entries;

	static IEntitySource ReadEntity(string id, EWC_WorldEditResponse resp, out WorldEditorAPI api)
	{
		if (id.IsEmpty())
		{
			resp.Refuse("invalid-request", "The entity id is empty");
			return null;
		}
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor)
		{
			resp.Refuse("module-unavailable", "The World Editor module is unavailable");
			return null;
		}
		Game game = GetGame();
		if (!game)
		{
			resp.Refuse("game-unavailable", "Workbench game state is unavailable");
			return null;
		}
		if (game.InPlayMode())
		{
			resp.Refuse("in-play-mode", "Workbench is in Play");
			return null;
		}
		api = editor.GetApi();
		if (!api)
		{
			resp.Refuse("api-unavailable", "The World Editor has no API");
			return null;
		}
		if (!api.GetWorld())
		{
			resp.Refuse("no-world", "No World is open in the World Editor");
			return null;
		}
		if (api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			resp.Refuse("editor-busy", "World Editor is restoring or running an edit action");
			return null;
		}
		IEntitySource entity = EWC_WorldEdit.FindEntity(api, id);
		if (!entity)
			resp.Refuse("entity-not-found", "The open World has no entity with that id");
		return entity;
	}

	static EWC_PropertyAddress Read(string id, string path, EWC_WorldEditResponse resp)
	{
		WorldEditorAPI api;
		IEntitySource entity = ReadEntity(id, resp, api);
		if (!entity)
			return null;
		return Resolve(entity, path, resp);
	}

	static BaseContainer Component(IEntitySource entity, string name, out int index)
	{
		BaseContainerList components = entity.GetObjectArray("components");
		int count = entity.GetComponentCount();
		if (components)
			count = components.Count();
		for (index = 0; index < count; index++)
		{
			BaseContainer component;
			if (components)
				component = components.Get(index);
			else
				component = entity.GetComponent(index);
			if (component && component.GetClassName() == name)
				return component;
		}
		return null;
	}

	static ContainerIdPathEntry Entry(string part)
	{
		int open = part.IndexOf("[");
		int close = part.IndexOf("]");
		if (!part.IsEmpty() && open == -1 && close == -1)
			return new ContainerIdPathEntry(part);
		if (open <= 0 || close != part.Length() - 1 || close <= open + 1)
			return null;
		string digits = part.Substring(open + 1, close - open - 1);
		for (int i = 0; i < digits.Length(); i++)
		{
			if (!digits.IsDigitAt(i))
				return null;
		}
		int index = digits.ToInt();
		if (index < 0 || digits.Length() > 10 || (digits.Length() == 10 && digits.Compare("2147483647") > 0))
			return null;
		return new ContainerIdPathEntry(part.Substring(0, open), index);
	}

	static EWC_PropertyAddress Resolve(IEntitySource entity, string path, EWC_WorldEditResponse resp)
	{
		EWC_PropertyAddress address = Walk(entity, path, resp);
		IEntitySource ancestor = IEntitySource.Cast(entity.GetAncestor());
		if (address && ancestor && !path.IsEmpty())
		{
			EWC_PropertyAddress inherited = Walk(ancestor, path, new EWC_WorldEditResponse());
			address.inheritedOwner = inherited && address.owner == inherited.owner;
		}
		return address;
	}

	static EWC_PropertyAddress Walk(IEntitySource entity, string path, EWC_WorldEditResponse resp)
	{
		EWC_PropertyAddress address = new EWC_PropertyAddress();
		address.top = entity;
		address.owner = entity;
		if (path.IsEmpty())
			return address;

		array<string> parts = {};
		path.Split(".", parts, false);
		foreach (int i, string part : parts)
		{
			ContainerIdPathEntry entry = Entry(part);
			if (!entry)
			{
				resp.Refuse("invalid-request", "Invalid property path segment: " + part);
				return null;
			}
			if (i == 0 && entry.Index < 0)
			{
				int componentIndex;
				BaseContainer component = Component(entity, part, componentIndex);
				if (component)
				{
					address.entries = {new ContainerIdPathEntry("components", componentIndex)};
					address.owner = component;
					continue;
				}
			}
			int varIndex = address.owner.GetVarIndex(entry.PropertyName);
			BaseContainer child;
			if (varIndex >= 0)
			{
				DataVarType type = address.owner.GetDataVarType(varIndex);
				if (entry.Index < 0 && type == DataVarType.OBJECT)
					child = address.owner.GetObject(entry.PropertyName);
				else if (entry.Index >= 0 && type == DataVarType.OBJECT_ARRAY)
				{
					BaseContainerList items = address.owner.GetObjectArray(entry.PropertyName);
					if (items && entry.Index < items.Count())
						child = items.Get(entry.Index);
				}
			}
			if (!child)
			{
				if (i == 0 && entry.Index < 0 && varIndex < 0)
					resp.Refuse("component-not-found", "No component or object named " + part);
				else
					resp.Refuse("property-not-found", "No object at " + part);
				return null;
			}
			if (!address.entries)
				address.entries = {};
			address.nested = true;
			address.entries.Insert(entry);
			address.owner = child;
		}
		return address;
	}

	int Member(string key, EWC_WorldEditResponse resp)
	{
		if (key.IsEmpty())
		{
			resp.Refuse("invalid-request", "The property key is empty");
			return -1;
		}
		int index = owner.GetVarIndex(key);
		if (index < 0)
			resp.Refuse("property-not-found", "No property named " + key);
		return index;
	}
}

class EWC_PropertyRow : JsonApiStruct
{
	string name;
	string typeName;
	string value;
	bool readable;
	string origin;

	void EWC_PropertyRow()
	{
		RegV("name");
		RegV("typeName");
		RegV("origin");
	}

	// Keep the editor's spelling when it round-trips. Nine significant digits distinguish f32 values.
	static string FloatText(float number)
	{
		string text = number.ToString();
		if (text.ToFloat() == number)
			return text;
		int decimals = Math.Max(0, 8 - Math.Floor(Math.Log10(Math.AbsFloat(number))));
		return number.ToString(-1, decimals);
	}

	void Read(EWC_PropertyAddress address, int index)
	{
		BaseContainer owner = address.owner;
		name = owner.GetVarName(index);
		origin = "default";
		for (BaseContainer current = owner; current; current = current.GetAncestor())
		{
			if (current.IsVariableSetDirectly(name))
			{
				if (current == owner && !address.inheritedOwner)
					origin = "direct";
				else
					origin = "inherited";
				break;
			}
		}
		switch (owner.GetDataVarType(index))
		{
			case DataVarType.STRING:
				typeName = "string";
				readable = owner.Get(name, value);
				break;
			case DataVarType.RESOURCE_NAME:
				typeName = "resource";
				readable = owner.Get(name, value);
				break;
			case DataVarType.INTEGER:
				typeName = "integer";
				int integer;
				readable = owner.Get(name, integer);
				if (readable)
					value = integer.ToString();
				break;
			case DataVarType.BOOLEAN:
				typeName = "bool";
				bool flag;
				readable = owner.Get(name, flag);
				if (readable)
					value = flag.ToString(true);
				break;
			case DataVarType.SCALAR:
				typeName = "float";
				float scalar;
				readable = owner.Get(name, scalar);
				if (readable)
					value = FloatText(scalar);
				break;
			case DataVarType.VECTOR3:
				typeName = "vector";
				vector coords;
				readable = owner.Get(name, coords);
				if (readable)
					value = FloatText(coords[0]) + " " + FloatText(coords[1]) + " " + FloatText(coords[2]);
				break;
			case DataVarType.OBJECT:
				typeName = "object";
				BaseContainer object = owner.GetObject(name);
				if (object)
				{
					readable = true;
					value = object.GetClassName();
				}
				break;
			default:
				typeName = "other";
		}
		if (readable)
			RegV("value");
	}
}

class EWC_MemberEditRequest : EWC_WorldEditRequest
{
	string id;
	string path;
	string key;

	void EWC_MemberEditRequest()
	{
		RegV("id");
		RegV("path");
		RegV("key");
	}
}

class EWC_MemberEdit : EWC_WorldEdit
{
	protected ref EWC_PropertyAddress m_Address;
	protected int m_VarIndex;

	override JsonApiStruct GetRequest()
	{
		return new EWC_MemberEditRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_MemberEditRequest req = EWC_MemberEditRequest.Cast(request);
		IEntitySource entity = AdmitEntity(api, req.id, response);
		if (!entity)
			return;
		m_Address = EWC_PropertyAddress.Resolve(entity, req.path, response);
		if (m_Address)
			m_VarIndex = m_Address.Member(req.key, response);
	}
}
