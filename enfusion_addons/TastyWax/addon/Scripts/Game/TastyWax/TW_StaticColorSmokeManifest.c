// Complete fixed-color particle effects or materials, with optional expansion across a color palette.
// An effect request selects a source emitter to tint and optionally matches its native light.
// Other emitters and all settings survive unchanged unless explicitly overridden.
// Palette templates reserve an eight-hex GUID namespace; the final eight digits
// encode the catalog index. Ordinary requests keep their authored output GUID.
// A palette's effects are generated several colors to a file, which SpawnOutput
// plays one color of; every other output plays as it is.
// Manifest filenames must contain "StaticColorSmoke" for Workbench discovery.

[BaseContainerProps()]
class TW_StaticColorSmokeSetting
{
	[Attribute("", UIWidgets.EditBox, "Serialized EmitterDef property name to override (e.g. Lifetime, EmittingTime, SizeMultiplier, BirthRate, WindInfluence, ShapeSize).")]
	protected string m_sProperty;

	[Attribute("0", UIWidgets.ComboBox, "Value type the property serializes as.", "", ParamEnumArray.FromEnum(TW_ESmokeOverrideType))]
	protected TW_ESmokeOverrideType m_eType;

	[Attribute("0", UIWidgets.EditBox, "Value when the type is FLOAT.")]
	protected float m_fFloatValue;

	[Attribute("0", UIWidgets.EditBox, "Value when the type is INTEGER.")]
	protected int m_iIntegerValue;

	[Attribute("0", UIWidgets.CheckBox, "Value when the type is BOOLEAN.")]
	protected bool m_bBooleanValue;

	[Attribute("0 0 0", UIWidgets.EditBox, "Value when the type is VECTOR.")]
	protected vector m_vVectorValue;

	string GetProperty() { return m_sProperty; }

	// Writes the override into the loaded emitter container. Returns false
	// when the container rejects the write (unknown property or wrong type).
	bool Apply(notnull BaseContainer emitter)
	{
		if (m_eType == TW_ESmokeOverrideType.FLOAT)
			return emitter.Set(m_sProperty, m_fFloatValue);
		if (m_eType == TW_ESmokeOverrideType.INTEGER)
			return emitter.Set(m_sProperty, m_iIntegerValue);
		if (m_eType == TW_ESmokeOverrideType.BOOLEAN)
			return emitter.Set(m_sProperty, m_bBooleanValue);
		return emitter.Set(m_sProperty, m_vVectorValue);
	}
}

[BaseContainerProps()]
class TW_StaticColorSmokeRequest
{
	[Attribute("", UIWidgets.EditBox, "Generated file base name (without extension). Must be unique within the manifest.")]
	protected string m_sOutputName;

	[Attribute("", UIWidgets.EditBox, "Authored 16-hex GUID for the generated resource. Must be unique; pick a fresh one per request and never reuse it elsewhere.")]
	protected string m_sOutputGuid;

	[Attribute("", UIWidgets.ResourceNamePicker, "Source master PTC, or a material whose Color and Emissive take the baked color. Multi-emitter effects require an explicit color emitter name.", "ptc emat")]
	protected ResourceName m_rSourceEffect;

	[Attribute("", UIWidgets.EditBox, "Emitter to tint. Empty requires one emitter. Use * to tint all emitters without setting overrides.")]
	protected string m_sColorEmitter;

	[Attribute("", UIWidgets.EditBox, "Optional emitter whose LightColorMast receives the same RGB. Its intensity curve is preserved.")]
	protected string m_sLightEmitter;

	[Attribute("255", UIWidgets.EditBox, "Baked color: red 0-255.", "0 255 1")]
	protected int m_iRed;

	[Attribute("255", UIWidgets.EditBox, "Baked color: green 0-255.", "0 255 1")]
	protected int m_iGreen;

	[Attribute("255", UIWidgets.EditBox, "Baked color: blue 0-255.", "0 255 1")]
	protected int m_iBlue;

	[Attribute("", UIWidgets.Object, "Serialized setting overrides applied to the tinted emitter or material.")]
	protected ref array<ref TW_StaticColorSmokeSetting> m_aSettings;

	string GetOutputName() { return m_sOutputName; }
	string GetOutputGuid() { return m_sOutputGuid; }
	ResourceName GetSourceEffect() { return m_rSourceEffect; }
	string GetColorEmitter() { return m_sColorEmitter; }
	string GetLightEmitter() { return m_sLightEmitter; }
	int GetRed() { return Math.Clamp(m_iRed, 0, 255); }
	int GetGreen() { return Math.Clamp(m_iGreen, 0, 255); }
	int GetBlue() { return Math.Clamp(m_iBlue, 0, 255); }

	// The source's extension: "ptc" for an effect, "emat" for a material.
	string GetOutputExtension()
	{
		string source = m_rSourceEffect;
		int dot = source.LastIndexOf(".");
		return source.Substring(dot + 1, source.Length() - dot - 1);
	}

	static TW_StaticColorSmokeRequest PaletteEntry(TW_StaticColorSmokeRequest source,
		TW_StaticSmokePaletteCatalog catalog, int index)
	{
		TW_StaticColorSmokeRequest entry = new TW_StaticColorSmokeRequest();
		entry.m_sOutputName = source.m_sOutputName + "_" + index.ToString(4);
		entry.m_sOutputGuid = source.m_sOutputGuid.Substring(0, 8) + index.ToString(8);
		entry.m_rSourceEffect = source.m_rSourceEffect;
		entry.m_sColorEmitter = source.m_sColorEmitter;
		entry.m_sLightEmitter = source.m_sLightEmitter;
		entry.m_aSettings = source.m_aSettings;
		catalog.GetRGB255(index, entry.m_iRed, entry.m_iGreen, entry.m_iBlue);
		return entry;
	}

	int GetSettingCount()
	{
		if (!m_aSettings)
			return 0;
		return m_aSettings.Count();
	}

	TW_StaticColorSmokeSetting GetSetting(int index)
	{
		if (!m_aSettings || index < 0 || index >= m_aSettings.Count())
			return null;
		return m_aSettings[index];
	}
}

[BaseContainerProps(configRoot: true)]
class TW_StaticColorSmokeManifest
{
	static const int MAX_REQUEST_COUNT = 64;

	[Attribute("Particles/Generated", UIWidgets.EditBox, "Addon-relative directory the baked files are written into (no leading $alias:, no leading or trailing slash).")]
	protected string m_sOutputDirectory;

	[Attribute("", UIWidgets.Object, "Build-time fixed-color smoke requests.")]
	protected ref array<ref TW_StaticColorSmokeRequest> m_aRequests;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional palette. Expands one template request into all catalog colors; reserve the template GUID's first eight hex digits and end it with eight zeroes.", "conf")]
	protected ResourceName m_rPaletteDefinition;

	protected ref TW_StaticSmokePaletteCatalog m_Palette;

	string GetOutputDirectory() { return m_sOutputDirectory; }
	ResourceName GetPaletteDefinition() { return m_rPaletteDefinition; }

	// Colors held by one generated output: a palette effect's file holds
	// several, in catalog order, and is named after the first.
	int GetColorsPerOutput()
	{
		if (m_Palette && m_aRequests[0].GetOutputExtension() == "ptc")
			return TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT;
		return 1;
	}

	protected bool LoadPalette(out string reason)
	{
		if (m_rPaletteDefinition.IsEmpty())
			return true;
		if (!m_aRequests || m_aRequests.Count() != 1 || !m_aRequests[0])
		{
			reason = "palette_template_count";
			return false;
		}
		TW_StaticColorSmokeRequest source = m_aRequests[0];
		string guid = source.GetOutputGuid();
		if (!IsValidGuid(guid) || guid.Substring(8, 8) != "00000000")
		{
			reason = "palette_guid_namespace";
			return false;
		}
		TW_StaticSmokePaletteCatalog catalog = TW_StaticSmokePalette.GetCatalog(m_rPaletteDefinition);
		int count = catalog.GetResourceCount();
		if (count < 1 || count > 4096)
		{
			reason = "palette_count";
			return false;
		}
		m_Palette = catalog;
		return true;
	}

	int GetRequestCount()
	{
		if (m_Palette)
			return m_Palette.GetResourceCount();
		if (!m_aRequests)
			return 0;
		return m_aRequests.Count();
	}

	TW_StaticColorSmokeRequest GetRequest(int index)
	{
		if (index < 0 || index >= GetRequestCount())
			return null;
		if (m_Palette)
			return TW_StaticColorSmokeRequest.PaletteEntry(m_aRequests[0], m_Palette, index);
		return m_aRequests[index];
	}

	// The generated resource name a request bakes into: authored GUID plus the
	// manifest-owned output directory. Runtime consumers reference the same
	// string from prefabs, so the derivation must stay trivial and stable.
	ResourceName GetOutputResource(int index)
	{
		if (index < 0 || index >= GetRequestCount())
			return "";
		TW_StaticColorSmokeRequest request = GetRequest(index - index % GetColorsPerOutput());
		if (!request)
			return "";
		return "{" + request.GetOutputGuid() + "}" + m_sOutputDirectory + "/"
			+ request.GetOutputName() + "." + request.GetOutputExtension();
	}

	// The palette output nearest an sRGB color; empty without a palette.
	ResourceName GetClosestOutput(int red, int green, int blue)
	{
		if (!m_Palette)
			return ResourceName.Empty;
		TW_StaticSmokeSelection selection = m_Palette.SelectClosest(red, green, blue);
		if (!selection || !selection.IsValid())
			return ResourceName.Empty;
		return GetOutputResource(selection.GetResourceIndex());
	}

	// Spawns a request's effect. A palette effect holds several colors that
	// would all play, so the other colors' emitters are finished before
	// anything simulates; the requested color plays as authored. Emitters
	// exist only once an effect plays, so params must keep PlayOnSpawn.
	ParticleEffectEntity SpawnOutput(int index, notnull ParticleEffectEntitySpawnParams params)
	{
		ResourceName output = GetOutputResource(index);
		if (output.IsEmpty())
			return null;
		ParticleEffectEntity effect = ParticleEffectEntity.SpawnParticleEffect(output, params);
		if (!effect || GetColorsPerOutput() == 1)
			return effect;

		Particles particles = effect.GetParticles();
		int colors = TW_ChromaticSmokeGeneratedResources.GetEffectColorCount(index, GetRequestCount());
		int emitters;
		if (particles)
			emitters = particles.GetNumEmitters();
		if (emitters == 0 || emitters % colors != 0)
		{
			PrintFormat(
				"TW_STATIC_COLOR_SMOKE_MANIFEST event=spawn_failed reason=output_emitters_differ_from_palette output=%1 emitters=%2 colors=%3 action=run_workbench_plugin plugin=\"TastyWax > Generate Static Color Smokes\"",
				output,
				emitters,
				colors,
				level: LogLevel.ERROR
			);
			SCR_EntityHelper.DeleteEntityAndChildren(effect);
			return null;
		}
		int colorEmitters = emitters / colors;
		int first = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(index, colorEmitters);
		for (int emitter = 0; emitter < emitters; emitter++)
		{
			if (emitter >= first && emitter < first + colorEmitters)
				continue;
			particles.SetParam(emitter, EmitterParam.BIRTH_RATE, 0.0);
			particles.SetParam(emitter, EmitterParam.BIRTH_RATE_RND, 0.0);
			particles.SetParam(emitter, EmitterParam.EMITTING_TIME, 0.0);
			particles.SetParam(emitter, EmitterParam.REPEAT, false);
		}
		return effect;
	}

	// Spawns the palette effect nearest an sRGB color; null without a palette.
	ParticleEffectEntity SpawnClosestOutput(int red, int green, int blue,
		notnull ParticleEffectEntitySpawnParams params)
	{
		if (!m_Palette)
			return null;
		TW_StaticSmokeSelection selection = m_Palette.SelectClosest(red, green, blue);
		if (!selection || !selection.IsValid())
			return null;
		return SpawnOutput(selection.GetResourceIndex(), params);
	}

	static TW_StaticColorSmokeManifest Load(ResourceName resourceName,
		out string reason)
	{
		reason = "unknown";
		if (resourceName.IsEmpty())
		{
			reason = "empty_resource";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		Resource resource = Resource.Load(resourceName);
		if (!resource || !resource.IsValid())
		{
			reason = "resource_load";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		BaseResourceObject resourceObject = resource.GetResource();
		if (!resourceObject)
		{
			reason = "resource_object";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		BaseContainer container = resourceObject.ToBaseContainer();
		if (!container)
		{
			reason = "base_container";
			LogLoadFailure(resourceName, reason);
			return null;
		}
		if (container.GetClassName() != "TW_StaticColorSmokeManifest")
		{
			reason = "container_class";
			return null;
		}

		TW_StaticColorSmokeManifest manifest = TW_StaticColorSmokeManifest.Cast(
			BaseContainerTools.CreateInstanceFromContainer(container));
		if (!manifest)
		{
			reason = "typed_instance";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		string validationReason;
		if (!manifest.LoadPalette(validationReason) || !manifest.Validate(validationReason))
		{
			reason = "validation_" + validationReason;
			LogLoadFailure(resourceName, reason);
			return null;
		}
		reason = "";
		return manifest;
	}

	bool Validate(out string reason)
	{
		reason = "";
		if (!IsValidOutputDirectory(m_sOutputDirectory))
		{
			reason = "output_directory";
			return false;
		}
		// A palette's generated names and GUIDs are unique by index.
		int requestCount;
		if (m_aRequests)
			requestCount = m_aRequests.Count();
		if (requestCount < 1)
		{
			reason = "no_requests";
			return false;
		}
		if (requestCount > MAX_REQUEST_COUNT && m_rPaletteDefinition.IsEmpty())
		{
			reason = "request_count";
			return false;
		}
		for (int index = 0; index < requestCount; index++)
		{
			TW_StaticColorSmokeRequest request = m_aRequests[index];
			string indexToken = "request_" + index.ToString() + "_";
			if (!request)
			{
				reason = indexToken + "null";
				return false;
			}
			if (request.GetOutputName().IsEmpty())
			{
				reason = indexToken + "output_name";
				return false;
			}
			if (!IsValidGuid(request.GetOutputGuid()))
			{
				reason = indexToken + "output_guid";
				return false;
			}
			if (request.GetSourceEffect().IsEmpty())
			{
				reason = indexToken + "source_effect";
				return false;
			}
			for (int otherIndex = 0; otherIndex < index; otherIndex++)
			{
				TW_StaticColorSmokeRequest other = m_aRequests[otherIndex];
				if (!other)
					continue;
				if (other.GetOutputName() == request.GetOutputName())
				{
					reason = indexToken + "duplicate_name";
					return false;
				}
				if (other.GetOutputGuid() == request.GetOutputGuid())
				{
					reason = indexToken + "duplicate_guid";
					return false;
				}
			}
			for (int settingIndex = 0; settingIndex < request.GetSettingCount(); settingIndex++)
			{
				TW_StaticColorSmokeSetting setting = request.GetSetting(settingIndex);
				string settingToken = indexToken + "setting_"
					+ settingIndex.ToString() + "_";
				if (!setting)
				{
					reason = settingToken + "null";
					return false;
				}
				if (setting.GetProperty().IsEmpty())
				{
					reason = settingToken + "property";
					return false;
				}
				// The baked color curve is owned by the request RGB.
				if (setting.GetProperty() == "Color")
				{
					reason = settingToken + "color_owned";
					return false;
				}
				for (int otherSetting = 0; otherSetting < settingIndex; otherSetting++)
				{
					TW_StaticColorSmokeSetting previous = request.GetSetting(otherSetting);
					if (previous && previous.GetProperty() == setting.GetProperty())
					{
						reason = settingToken + "duplicate_property";
						return false;
					}
				}
			}
		}
		return true;
	}

	protected static bool IsValidOutputDirectory(string directory)
	{
		if (directory.IsEmpty())
			return false;
		if (directory.IndexOf("$") >= 0 || directory.IndexOf("\\") >= 0
			|| directory.IndexOf("..") >= 0 || directory.IndexOf(":") >= 0)
			return false;
		if (directory.Substring(0, 1) == "/")
			return false;
		if (directory.Substring(directory.Length() - 1, 1) == "/")
			return false;
		return true;
	}

	protected static bool IsValidGuid(string guid)
	{
		if (guid.Length() != 16)
			return false;
		for (int index = 0; index < 16; index++)
		{
			if ("0123456789ABCDEF".IndexOf(guid.Substring(index, 1)) < 0)
				return false;
		}
		return true;
	}

	protected static void LogLoadFailure(ResourceName resourceName, string stage)
	{
		PrintFormat(
			"TW_STATIC_COLOR_SMOKE_MANIFEST event=load_failed stage=%1 resource=%2",
			stage,
			resourceName,
			level: LogLevel.ERROR
		);
	}
}
