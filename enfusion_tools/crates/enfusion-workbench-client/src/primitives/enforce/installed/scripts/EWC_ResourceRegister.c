class EWC_ResourceSourceRequest : JsonApiStruct
{
	int expectedRuntimeGeneration;
	string expectedProjectId;
	string expectedProjectGuid;
	string expectedProjectFile;

	void EWC_ResourceSourceRequest()
	{
		RegV("expectedRuntimeGeneration");
		RegV("expectedProjectId");
		RegV("expectedProjectGuid");
		RegV("expectedProjectFile");
	}

	ResourceManager Bind(EWC_ResourceSourceResponse resp)
	{
		if (expectedRuntimeGeneration == 0 || expectedRuntimeGeneration != EWC_Ping.s_RuntimeGeneration)
		{
			resp.Fail("stale-generation", "The resource operation requires the current helper generation");
			return null;
		}

		Game game = GetGame();
		if (game && game.InPlayMode())
		{
			resp.Fail("not-edit-mode", "The resource operation requires Workbench edit mode");
			return null;
		}
		if (!MatchesProject())
		{
			resp.Fail("project-binding-changed", "The exact loaded project and project directory could not be confirmed");
			return null;
		}

		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager)
		{
			resp.Fail("module-unavailable", "The Resource Manager is unavailable");
			return null;
		}
		return manager;
	}

	bool ResolveSource(EWC_ResourceSourceResponse resp, string relativePath, string expectedAbsolutePath, bool modelOnly, out string absolutePath)
	{
		if ((modelOnly && !IsModel(relativePath)) || !IsSourcePath(relativePath))
		{
			string expected = "resource source";
			if (modelOnly)
				expected = ".fbx";
			resp.Fail("unsupported-resource-path", "Expected a project-relative " + expected + ": " + relativePath);
			return false;
		}
		string qualifiedPath = ProjectPrefix() + relativePath;
		expectedAbsolutePath = Separators(expectedAbsolutePath);
		if (ProjectDirectory() + "/" + relativePath != expectedAbsolutePath
			|| !Workbench.GetAbsolutePath(qualifiedPath, absolutePath, true)
			|| Separators(absolutePath) != expectedAbsolutePath)
		{
			resp.Fail("resource-binding-changed", "The exact project-local source could not be resolved: " + qualifiedPath);
			return false;
		}
		return true;
	}

	string ProjectPrefix()
	{
		return "$" + expectedProjectId + ":";
	}

	string ProjectDirectory()
	{
		string projectFile = Separators(expectedProjectFile);
		return projectFile.Substring(0, projectFile.LastIndexOf("/"));
	}

	protected bool MatchesProject()
	{
		string projectFile = Separators(expectedProjectFile);
		int separator = projectFile.LastIndexOf("/");
		if (separator < 2 || !Lower(projectFile).EndsWith(".gproj") || expectedProjectGuid.IsEmpty())
			return false;

		array<string> loaded = {};
		GameProject.GetLoadedAddons(loaded);
		int matches;
		bool exactGuid;
		foreach (string guid : loaded)
		{
			if (GameProject.GetAddonID(guid) != expectedProjectId)
				continue;
			matches++;
			exactGuid = Lower(guid) == Lower(expectedProjectGuid) && !GameProject.IsVanillaAddon(guid);
		}
		if (matches != 1 || !exactGuid)
			return false;
		int basename = separator + 1;
		string expectedName = projectFile.Substring(basename, projectFile.Length() - basename);
		string resolvedProject;
		return Workbench.GetAbsolutePath(ProjectPrefix() + expectedName, resolvedProject, true)
			&& Separators(resolvedProject) == projectFile;
	}

	static bool IsModel(string path)
	{
		return Lower(path).EndsWith(".fbx");
	}

	static bool IsMaterial(string path)
	{
		return Lower(path).EndsWith(".emat");
	}

	protected static bool IsSourcePath(string path)
	{
		string forbidden = "\\:*?\"<>|{}$";
		for (int i = 0; i < path.Length(); i++)
		{
			int ascii = path.ToAscii(i);
			if ((ascii >= 0 && ascii < 32) || ascii == 127 || forbidden.Contains(path.Get(i)))
				return false;
		}
		array<string> parts = {};
		path.Split("/", parts, false);
		foreach (string part : parts)
		{
			if (part.IsEmpty() || part.EndsWith(".") || part.EndsWith(" "))
				return false;
		}
		if (parts.IsEmpty())
			return false;
		string name = parts[parts.Count() - 1];
		return name.LastIndexOf(".") > 0 && !Lower(name).EndsWith(".meta");
	}

	static bool MatchesResource(ResourceName name, string resourcePath)
	{
		return name.IsExternal() && !name.StartsWith("{0000000000000000}")
			&& Separators(name.GetPath()) == resourcePath;
	}

	static bool HasOpenMaterial(ResourceManager manager, string relative, string qualified, string absolute)
	{
		relative = Lower(relative);
		qualified = Lower(qualified);
		absolute = Lower(Separators(absolute));
		int count = manager.GetNumContainers();
		for (int i = 0; i < count; i++)
		{
			BaseContainer container = manager.GetContainer(i);
			if (!container)
				continue;
			ResourceName resource = container.GetResourceName();
			string openPath = resource.GetPath();
			if (openPath.IsEmpty())
				openPath = resource;
			openPath = Lower(Separators(openPath));
			if (openPath == relative || openPath == qualified || openPath == absolute)
				return true;
		}
		return false;
	}

	protected static string Separators(string path)
	{
		path.Replace("\\", "/");
		return path;
	}

	protected static string Lower(string value)
	{
		value.ToLower();
		return value;
	}
}

class EWC_ResourceSourceResponse : EWC_Response
{
	void Fail(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

class EWC_ResourceRegisterRequest : EWC_ResourceSourceRequest
{
	ref array<string> relativePaths = {};
	// The resource each source is expected to register as.
	ref array<string> resourcePaths = {};

	void EWC_ResourceRegisterRequest()
	{
		RegV("relativePaths");
		RegV("resourcePaths");
	}
}

// An error status says that nothing was dispatched for the source.
class EWC_ResourceRegistration : EWC_ResourceSourceResponse
{
	string resourceName;

	void EWC_ResourceRegistration()
	{
		RegV("resourceName");
	}

	// What the dispatched native call left undone.
	void Describe(string reason, string detail)
	{
		code = reason;
		message = detail;
	}
}

class EWC_ResourceRegisterResponse : EWC_ResourceSourceResponse
{
	ref array<ref EWC_ResourceRegistration> registrations = {};

	void EWC_ResourceRegisterResponse()
	{
		RegV("registrations");
	}
}

class EWC_ResourceRegister : NetApiHandler
{
	protected ref TextureTypes m_TextureTypes;

	override JsonApiStruct GetRequest()
	{
		return new EWC_ResourceRegisterRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ResourceRegisterRequest req = EWC_ResourceRegisterRequest.Cast(request);
		EWC_ResourceRegisterResponse resp = new EWC_ResourceRegisterResponse();
		ResourceManager manager = req.Bind(resp);
		if (!manager)
			return resp;
		int count = req.relativePaths.Count();
		if (count == 0 || count != req.resourcePaths.Count())
		{
			resp.Fail("invalid-request", "Expected one resource path for each source");
			return resp;
		}

		resp.status = "ok";
		array<string> textures = {};
		for (int i = 0; i < count; i++)
		{
			EWC_ResourceRegistration registration = new EWC_ResourceRegistration();
			resp.registrations.Insert(registration);
			Register(req, manager, registration, req.relativePaths[i], req.resourcePaths[i], textures);
		}
		// One build for every texture, with the import settings the texture checks fixed.
		if (!textures.IsEmpty())
			manager.RebuildResourceFiles(textures, "PC");
		return resp;
	}

	protected void Register(EWC_ResourceRegisterRequest req, ResourceManager manager, EWC_ResourceRegistration resp,
		string relativePath, string resourcePath, notnull array<string> textures)
	{
		string projectPrefix = req.ProjectPrefix();
		string absolutePath;
		if (!req.ResolveSource(resp, relativePath, req.ProjectDirectory() + "/" + relativePath, false, absolutePath))
			return;
		bool model = EWC_ResourceSourceRequest.IsModel(relativePath);
		string resourceAbsolute = req.ProjectDirectory() + "/" + resourcePath;
		MetaFile meta = manager.GetMetaFile(absolutePath);
		if (meta)
		{
			ResourceName existing = meta.GetResourceID();
			resp.resourceName = existing;
			if (EWC_ResourceSourceRequest.MatchesResource(existing, resourcePath))
				resp.Fail("already-registered", "The resource is already registered: " + existing);
			else
				resp.Fail("registration-conflict", "Existing resource metadata has a different identity");
			return;
		}
		if (EWC_ResourceSourceRequest.IsMaterial(relativePath)
			&& EWC_ResourceSourceRequest.HasOpenMaterial(manager, relativePath, projectPrefix + relativePath, absolutePath))
		{
			resp.Fail("target-open", "The material is open in the Resource Manager");
			return;
		}
		if (FileIO.FileExists(resourceAbsolute + ".meta") || FileIO.FileExists(projectPrefix + resourcePath + ".meta"))
		{
			resp.Fail("metadata-exists", "The metadata path is already occupied: " + resourceAbsolute + ".meta");
			return;
		}
		if (resourcePath != relativePath
			&& (FileIO.FileExists(resourceAbsolute) || FileIO.FileExists(projectPrefix + resourcePath)))
		{
			resp.Fail("output-exists", "The resource output already exists: " + resourceAbsolute);
			return;
		}
		string intermediate = FilePath.StripExtension(absolutePath) + ".txo";
		if (model && FileIO.FileExists(intermediate))
		{
			resp.Fail("output-exists", "The model intermediate already exists: " + intermediate);
			return;
		}

		bool accepted = manager.RegisterResourceFile(absolutePath, model);
		resp.status = "ok";
		if (!accepted)
		{
			resp.Describe("register-rejected", "The Resource Manager rejected registration of " + absolutePath);
			return;
		}
		// The build can still be running. Its identity is read from the finished files.
		if (model)
			return;
		meta = manager.GetMetaFile(absolutePath);
		ResourceName registered;
		if (meta)
			registered = meta.GetResourceID();
		resp.resourceName = registered;
		// The client checks the files.
		if (registered.IsEmpty())
		{
			resp.Describe("registration-unobserved", "The native call accepted registration but reported no resource name");
			return;
		}
		if (!EWC_ResourceSourceRequest.MatchesResource(registered, resourcePath))
		{
			resp.Describe("registration-conflict", "The returned resource identity does not match " + resourcePath);
			return;
		}
		BaseContainerList configurations = meta.GetObjectArray("Configurations");
		if (!configurations || configurations.Count() == 0 || !IsImage(configurations.Get(0).GetClassName()))
			return;
		// The stock RegisterResource handler's texture checks.
		if (!m_TextureTypes)
			m_TextureTypes = new TextureTypes();
		m_TextureTypes.DoChecks(TextureIssueOp.Fix, registered, meta);
		meta.Save();
		textures.Insert(absolutePath);
	}
}
