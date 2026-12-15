// Logical smoke source composed from fixed-color swatch PTCs.
//
// A source is a composition of member master PTCs (a "virtual PTC"): either
// the legacy single reference or an authored ordered list. Each member owns a
// generated palette beside it, and compositions referencing the same member
// share that palette. A member may hold several emitters and every one plays:
// with physics puffs on each puff, so one member can carry an attached
// LocalTransform 1 emitter and a LocalTransform 0 trail; otherwise in one
// fixed-position effect, such as emitters paired by LodMin/LodMax.
//
// Callers keep selecting arbitrary RGB. TastyWax resolves that request to the
// nearest built-in swatch color and materializes one swatch effect per member
// slot, all wearing the same color, each replaying its member's captured
// runtime profile. A color transition stops new births on the previous
// color's effects while their live particles drain, preserving the existing
// transition/lifecycle behavior without blends.

[EntityEditorProps(category: "GameScripted/TastyWax", description: "Logical smoke source mapped to one built-in static smoke color.", color: "255 96 176 255", style: "box")]
class TW_ChromaticSmokeEmitterEntityClass : GenericEntityClass
{
}

class TW_ChromaticSmokeEmitterEntity : GenericEntity
{
#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		int markerColor = Color.WHITE;
		TW_ChromaticSmokeEmitterComponent emitter =
			TW_ChromaticSmokeEmitterComponent.Cast(
				FindComponent(TW_ChromaticSmokeEmitterComponent)
			);
		if (emitter)
			markerColor = emitter.GetWorkbenchMarkerColor();

		vector origin = GetOrigin();
		Shape markerArrow = Shape.CreateArrow(
			origin,
			origin + Vector(0, 5, 0),
			0.5,
			markerColor,
			ShapeFlags.ONCE | ShapeFlags.NOZBUFFER
		);
		super._WB_AfterWorldUpdate(timeSlice);
	}
#endif
}

[ComponentEditorProps(category: "GameScripted/TastyWax", description: "Master-profile smoke composed from signature-keyed static-color palette PTCs")]
class TW_ChromaticSmokeEmitterComponentClass : ScriptComponentClass
{
}

class TW_ChromaticSmokeEmitterComponent : ScriptComponent
{
	protected static const int INITIALIZE_DELAY_MS = 100;
	// Member slot targeted by the legacy single-member convenience setters
	// (SetLifetime, SetVelocity, ...).
	protected static const int EMITTER_INDEX = 0;
	// Member slot N plays as the Nth effect. Its profile replays onto every
	// emitter of the selected color; slot overrides and the slot birth rate
	// address this one of them.
	protected static const int SWATCH_EMITTER_INDEX = 0;

	[Attribute("1", UIWidgets.CheckBox, "Allow this placed smoke object to emit. Disable it without deleting the authored instance.", category: "Tasty Wax/Source")]
	protected bool m_bEnabled;

	[Attribute("1", UIWidgets.CheckBox, "Begin emitting after graphical-client initialization.", category: "Tasty Wax/Source")]
	protected bool m_bEmitOnStart;

	[Attribute("0", UIWidgets.CheckBox, "Use the source's physical velocity for attached particle effects, as on vanilla thrown grenades.", category: "Tasty Wax/Source")]
	protected bool m_bUseParentAsVelocitySource;

	[Attribute("0", UIWidgets.CheckBox, "Also simulate native occluding emitters on a dedicated server. The engine omits purely visual members there.", category: "Tasty Wax/Source")]
	protected bool m_bPlayOnHeadlessClient;

	[Attribute("0", UIWidgets.CheckBox, "Move each smoke puff independently with scenery and particle-containment collision. Every emitter of a member PTC plays on the puff: LocalTransform 1 emitters ride with it, LocalTransform 0 emitters leave a world-space trail born at the puff's speed.", category: "Tasty Wax/Puff Motion")]
	protected bool m_bPhysicsPuffs;

	[Attribute("0 0 0", UIWidgets.Coords, "Launch rotation in yaw, pitch, roll degrees relative to this source. Zero emits along local +Y; Launch Cone Angles spread around this direction. Applies to new puffs.", category: "Tasty Wax/Puff Motion")]
	protected vector m_vPuffEmissionAngles;

	[Attribute("1", UIWidgets.CheckBox, "Collide independent puffs with terrain, static scenery and particle-containment walls. Applies to new puffs.", category: "Tasty Wax/Puff Motion")]
	protected bool m_bPuffCollisionsEnabled;

	[Attribute("1", UIWidgets.EditBox, "Maximum puffs per member and color that are still emitting. Puffs past their lifetime keep fading without counting. Old colors finish after a color change.", "1 256 1", category: "Tasty Wax/Puff Motion")]
	protected int m_iMaxPhysicsPuffs;

	[Attribute("0.25", UIWidgets.EditBox, "Radius used to detect contact with scenery, in metres.", "0.01 10 0.01", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffCollisionRadius;

	[Attribute("0.8", UIWidgets.Slider, "Normal restitution: 1 preserves impact speed; 0 removes the speed into the wall and stops a head-on puff. Tangential speed is preserved. Puff air resistance and gravity still apply.", "0 1 0.01", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffBounce;

	[Attribute("1", UIWidgets.EditBox, "Puffs launched per second by each member while emitting. Each member starts at a random point of its first interval.", "0 100 0.01", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffsPerSecond;

	[Attribute("0", UIWidgets.EditBox, "Random extra puffs per second, between zero and this value, drawn once per launch and held until the next.", "0 100 0.01", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffsPerSecondRandom;

	[Attribute("1", UIWidgets.EditBox, "Launch speed in metres per second.", "0 1000 0.1", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffLaunchSpeed;

	[Attribute("0", UIWidgets.EditBox, "Random extra launch speed per puff, between zero and this value.", "0 1000 0.1", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffLaunchSpeedRandom;

	[Attribute("0 0 0", UIWidgets.Coords, "Random launch spread in yaw, pitch, roll degrees. Each axis turns the launch direction by up to plus or minus its value.", category: "Tasty Wax/Puff Motion")]
	protected vector m_vPuffLaunchConeAngles;

	[Attribute("0 0 0", UIWidgets.Coords, "Size in metres of the box around this source in which each puff starts.", category: "Tasty Wax/Puff Motion")]
	protected vector m_vPuffSpawnBoxSize;

	[Attribute("0", UIWidgets.EditBox, "Multiplier on world gravity. Negative values make puffs rise.", "-10 10 0.001", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffGravityScale;

	[Attribute("0", UIWidgets.EditBox, "Random extra gravity multiplier per puff, between zero and this value.", "-10 10 0.001", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffGravityScaleRandom;

	[Attribute("0", UIWidgets.EditBox, "Exponential velocity decay rate per second.", "0 100 0.001", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffAirResistance;

	[Attribute("0", UIWidgets.EditBox, "Random extra air resistance per puff, between zero and this value.", "0 100 0.001", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffAirResistanceRandom;

	[Attribute("10", UIWidgets.EditBox, "Seconds each puff emits. Its particles then finish their own lifetime before the puff is removed.", "0 600 0.1", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffLifetime;

	[Attribute("0", UIWidgets.EditBox, "Random extra seconds of emission per puff, between zero and this value.", "0 600 0.1", category: "Tasty Wax/Puff Motion")]
	protected float m_fPuffLifetimeRandom;

	[Attribute("0", UIWidgets.EditBox, "Radius in metres of a point light at each puff's centre, in the puff's color. Zero adds no light. The light fades out with the puff's attached particles after it stops emitting. Applies to new puffs.", "0 1000 0.1", category: "Tasty Wax/Puff Light")]
	protected float m_fPuffLightRadius;

	[Attribute("5", UIWidgets.EditBox, "Puff light brightness in EV; each step up doubles it. Applies to new puffs.", "-10 20 0.1", category: "Tasty Wax/Puff Light")]
	protected float m_fPuffLightLV;

	[Attribute("", UIWidgets.ResourceNamePicker, "Consumer-owned member master PTC. Workbench generates its private palette beside it. Ignored when the composition list below is non-empty.", "ptc", category: "Tasty Wax/Source")]
	protected ResourceName m_rReferenceParticleEffect;

	[Attribute("", UIWidgets.ResourceAssignArray, "Composition: ordered member master PTCs forming this smoke source (a virtual multi-emitter effect). Leave empty to use the single reference above.", "ptc", category: "Tasty Wax/Source")]
	protected ref array<ResourceName> m_aReferenceParticleEffects;

	[Attribute("{C662000000000001}Configs/TW_StaticSmokePalette.conf", UIWidgets.ResourceNamePicker, "Color definition for every member of this composition. Choose a separate definition for independent hue, saturation and brightness counts.", "conf", category: "Tasty Wax/Color")]
	protected ResourceName m_rPaletteDefinition;
	protected ref TW_StaticSmokePaletteCatalog m_PaletteCatalog;

	[Attribute("255", UIWidgets.EditBox, "Initial requested red channel, 0-255. The nearest static smoke color is selected.", "0 255 1", category: "Tasty Wax/Color")]
	protected int m_iInitialRed;

	[Attribute("255", UIWidgets.EditBox, "Initial requested green channel, 0-255. The nearest static smoke color is selected.", "0 255 1", category: "Tasty Wax/Color")]
	protected int m_iInitialGreen;

	[Attribute("255", UIWidgets.EditBox, "Initial requested blue channel, 0-255. The nearest static smoke color is selected.", "0 255 1", category: "Tasty Wax/Color")]
	protected int m_iInitialBlue;

	protected IEntity m_Owner;
	protected ref TW_SmokeProfileSnapshot m_ProfileSnapshot;
	// Resolved composition: one member master PTC per slot, with its captured
	// runtime profile. Built during initialization.
	protected ref array<ResourceName> m_aCompositionMembers = {};
	protected ref array<ref TW_SmokeProfileSnapshot> m_aSlotSnapshots = {};
	protected TW_ChromaticSmokeEmitterComponent m_ReferenceEmitterSource;
	// One entity group per materialized color: group[slot] is the spawned
	// swatch effect for member slot <slot>.
	protected ref map<int, ref array<ParticleEffectEntity>> m_mColorEffects =
		new map<int, ref array<ParticleEffectEntity>>();
	protected ref array<int> m_aActiveColorIndices = {};
	protected ref array<int> m_aDrainingColorIndices = {};
	protected ref array<ref TW_SmokeEmitterOverride> m_aOverrides = {};
	protected ref TW_StaticSmokeSelection m_SelectedColor;
	// Effective per-master-emitter birth rates driven onto active effects.
	protected ref array<float> m_aBirthRates = {};
	protected float m_fRequestedBirthRate;
	protected bool m_bBirthRateOverridden;
	protected bool m_bEmissionRequested;
	protected bool m_bInitialized;
	protected bool m_bUseFrameEvent = true;
	protected bool m_bDrainCleanupScheduled;
	protected ref array<TW_SmokePuffCarrier> m_aPhysicsPuffs = {};
	protected ref array<float> m_aPuffBirthBudgets = {};
	// Puffs per second held by each member until its next launch, so the random share is drawn per puff rather than averaged away per frame.
	protected ref array<float> m_aPuffBirthRates = {};
	protected ref Resource m_PuffResource;
	protected ref TW_SmokePuffFlight m_PuffFlight;
	protected ref array<string> m_aDisabledPuffEmitters = {};
	protected int m_iPuffsSpawned;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		m_PuffFlight = new TW_SmokePuffFlight();
		m_PuffFlight.PuffsPerSecond = m_fPuffsPerSecond;
		m_PuffFlight.PuffsPerSecondRandom = m_fPuffsPerSecondRandom;
		m_PuffFlight.LaunchSpeed = m_fPuffLaunchSpeed;
		m_PuffFlight.LaunchSpeedRandom = m_fPuffLaunchSpeedRandom;
		m_PuffFlight.LaunchConeAngles = m_vPuffLaunchConeAngles;
		m_PuffFlight.SpawnBoxSize = m_vPuffSpawnBoxSize;
		m_PuffFlight.GravityScale = m_fPuffGravityScale;
		m_PuffFlight.GravityScaleRandom = m_fPuffGravityScaleRandom;
		m_PuffFlight.AirResistance = m_fPuffAirResistance;
		m_PuffFlight.AirResistanceRandom = m_fPuffAirResistanceRandom;
		m_PuffFlight.Lifetime = m_fPuffLifetime;
		m_PuffFlight.LifetimeRandom = m_fPuffLifetimeRandom;
		m_SelectedColor = GetPaletteCatalog().SelectClosest(
			m_iInitialRed,
			m_iInitialGreen,
			m_iInitialBlue
		);
		m_bEmissionRequested = m_bEnabled && m_bEmitOnStart;

		if (!GetGame() || (System.IsConsoleApp() && !m_bPlayOnHeadlessClient))
			return;

		GetOrCreateProfileSnapshot();
		GetGame().GetCallqueue().CallLater(
			InitializeEffect,
			INITIALIZE_DELAY_MS,
			false
		);
	}

	override void OnDelete(IEntity owner)
	{
		foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
			if (puff && !puff.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(puff);
		m_aPhysicsPuffs.Clear();
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(InitializeEffect);
			GetGame().GetCallqueue().Remove(CleanupDrainedEffects);
		}

		m_ProfileSnapshot = null;
		m_aCompositionMembers.Clear();
		m_aSlotSnapshots.Clear();
		m_ReferenceEmitterSource = null;
		foreach (int resourceIndex, array<ParticleEffectEntity> group : m_mColorEffects)
		{
			foreach (ParticleEffectEntity effect : group)
				DeleteEffect(effect);
		}
		m_mColorEffects.Clear();
		m_aActiveColorIndices.Clear();
		m_aDrainingColorIndices.Clear();
		m_aOverrides.Clear();
		m_SelectedColor = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	bool SetColorRGB(int red, int green, int blue)
	{
		TW_StaticSmokeSelection selection =
			GetPaletteCatalog().SelectClosest(red, green, blue);
		if (!selection || !selection.IsValid())
			return false;

		if (m_bInitialized && m_bEmissionRequested)
			return TransitionToSelection(selection);

		m_SelectedColor = selection;
		return true;
	}

	// Compatibility alias for callers written against the former blend engine.
	bool SetBlendColorRGB(int red, int green, int blue)
	{
		return SetColorRGB(red, green, blue);
	}

	bool StartEmission()
	{
		if (!m_bEnabled)
			return false;

		m_bEmissionRequested = true;
		if (!m_bInitialized)
			return true;

		return ActivateSelectedColor();
	}

	bool SetPhysicsPuffs(bool enabled)
	{
		if (m_bInitialized)
			return false;
		m_bPhysicsPuffs = enabled;
		return true;
	}

	// Select the engine update event for the source's fixed-position effects.
	bool SetUseFrameEvent(bool enabled)
	{
		if (m_bInitialized)
			return false;
		m_bUseFrameEvent = enabled;
		return true;
	}

	// Settings are sampled at birth; already emitted puffs keep their motion.
	void ConfigurePhysicsPuffs(vector emissionAngles, bool collisionsEnabled,
		float collisionRadius, float bounce, int maxPuffs)
	{
		m_vPuffEmissionAngles = emissionAngles;
		m_bPuffCollisionsEnabled = collisionsEnabled;
		m_fPuffCollisionRadius = Math.Clamp(collisionRadius, 0.01, 10.0);
		m_fPuffBounce = Math.Clamp(bounce, 0.0, 1.0);
		m_iMaxPhysicsPuffs = Math.Clamp(maxPuffs, 1, 256);
	}

	// Replaces the attribute-authored flight. Sampled at birth like the settings above.
	void ConfigurePuffFlight(notnull TW_SmokePuffFlight flight)
	{
		m_PuffFlight = flight;
	}

	// Sampled at birth like the settings above. A zero radius adds no light.
	void ConfigurePuffLight(float radius, float lv)
	{
		m_fPuffLightRadius = Math.Max(radius, 0.0);
		m_fPuffLightLV = lv;
	}

	// Sampled at birth like the settings above. Puffs play every emitter of
	// their swatch except those named here; an empty list plays them all.
	void ConfigureDisabledPuffEmitters(notnull array<string> emitterNames)
	{
		m_aDisabledPuffEmitters.Copy(emitterNames);
	}

	bool UsesPhysicsPuffs() { return m_bPhysicsPuffs; }
	int GetPuffsSpawned() { return m_iPuffsSpawned; }
	int GetPhysicsPuffs(notnull array<TW_SmokePuffCarrier> puffs)
	{
		int initialCount = puffs.Count();
		foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
			if (puff && !puff.IsDeleted())
				puffs.Insert(puff);
		return puffs.Count() - initialCount;
	}

	ResourceName GetPaletteDefinition()
	{
		return TW_StaticSmokePalette.NormalizeDefinition(m_rPaletteDefinition);
	}

	TW_StaticSmokePaletteCatalog GetPaletteCatalog()
	{
		if (!m_PaletteCatalog)
			m_PaletteCatalog = TW_StaticSmokePalette.GetCatalog(GetPaletteDefinition());
		return m_PaletteCatalog;
	}

	// Configure before initialization, while no color-indexed effects exist.
	bool SetPaletteDefinition(ResourceName definitionResource)
	{
		if (m_bInitialized)
			return false;
		TW_StaticSmokePaletteCatalog catalog = TW_StaticSmokePalette.GetCatalog(definitionResource);
		if (catalog.GetResourceCount() < 1)
			return false;
		int red = m_iInitialRed;
		int green = m_iInitialGreen;
		int blue = m_iInitialBlue;
		if (m_SelectedColor)
			m_SelectedColor.GetRequestedRGB(red, green, blue);
		m_rPaletteDefinition = catalog.GetDefinitionResource();
		m_PaletteCatalog = catalog;
		m_SelectedColor = catalog.SelectClosest(red, green, blue);
		return m_SelectedColor && m_SelectedColor.IsValid();
	}

	bool SetReferenceEmitterSource(
		notnull TW_ChromaticSmokeEmitterComponent referenceSource)
	{
		if (referenceSource == this || m_bInitialized)
			return false;

		if (!SetPaletteDefinition(referenceSource.GetPaletteDefinition()))
			return false;

		m_ReferenceEmitterSource = referenceSource;
		m_bUseParentAsVelocitySource = referenceSource.m_bUseParentAsVelocitySource;
		m_bPlayOnHeadlessClient = referenceSource.m_bPlayOnHeadlessClient;
		m_ProfileSnapshot = null;
		m_rReferenceParticleEffect =
			referenceSource.m_rReferenceParticleEffect;
		m_aReferenceParticleEffects = {};
		if (referenceSource.m_aReferenceParticleEffects)
		{
			foreach (ResourceName member : referenceSource.m_aReferenceParticleEffects)
				m_aReferenceParticleEffects.Insert(member);
		}
		return true;
	}

	bool SetProfileSnapshot(notnull TW_SmokeProfileSnapshot snapshot)
	{
		if (m_bInitialized || !snapshot.IsValid())
			return false;

		m_ProfileSnapshot = snapshot;
		m_ReferenceEmitterSource = null;
		m_rReferenceParticleEffect = snapshot.GetSourceParticleEffect();
		return true;
	}

	TW_SmokeProfileSnapshot GetOrCreateProfileSnapshot()
	{
		if (m_ProfileSnapshot && m_ProfileSnapshot.IsValid())
			return m_ProfileSnapshot;

		if (m_ReferenceEmitterSource)
		{
			m_ProfileSnapshot =
				m_ReferenceEmitterSource.GetOrCreateProfileSnapshot();
			return m_ProfileSnapshot;
		}

		if (!m_Owner || !m_Owner.GetWorld())
			return null;

		m_ProfileSnapshot = TW_SmokeProfileCache.GetOrCreate(
			m_rReferenceParticleEffect,
			m_Owner.GetWorld()
		);
		return m_ProfileSnapshot;
	}

	// Legacy external replay contract: the target must have the master's
	// emitter layout (same indices). Composed swatch effects are replayed
	// per-slot internally instead.
	bool ApplyReferenceEmitterSettingsTo(ParticleEffectEntity target)
	{
		if (!target || target.IsDeleted())
			return false;

		TW_SmokeProfileSnapshot snapshot = GetOrCreateProfileSnapshot();
		Particles targetParticles = target.GetParticles();
		if (!snapshot || !targetParticles)
			return false;

		snapshot.Apply(targetParticles);
		return true;
	}

	void SetEnabled(bool enabled)
	{
		m_bEnabled = enabled;
		if (!enabled)
			StopEmission();
	}

	bool IsEnabled() { return m_bEnabled; }

	void StopEmission()
	{
		m_bEmissionRequested = false;
		if (m_bPhysicsPuffs)
		{
			// Reseeded so the next start staggers the members again.
			for (int slot = 0; slot < m_aPuffBirthBudgets.Count(); slot++)
				SeedPuffBirthSlot(slot);
			// Puffs in flight stop birthing too and finish fading.
			foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
				if (puff && !puff.IsDeleted())
					puff.StopEmitting();
			return;
		}
		StopActiveEffects();
	}

	bool IsEmissionRequested() { return m_bEmissionRequested; }
	bool IsInitialized() { return m_bInitialized; }

	vector GetRequestedRGB01()
	{
		if (!m_SelectedColor)
			return vector.Zero;
		int red;
		int green;
		int blue;
		m_SelectedColor.GetRequestedRGB(red, green, blue);
		return Vector(red / 255.0, green / 255.0, blue / 255.0);
	}

	vector GetSelectedRGB01()
	{
		if (!m_SelectedColor)
			return vector.Zero;
		int red;
		int green;
		int blue;
		m_SelectedColor.GetResolvedRGB(red, green, blue);
		return Vector(red / 255.0, green / 255.0, blue / 255.0);
	}

	vector GetResolvedRGB01() { return GetSelectedRGB01(); }
	TW_StaticSmokeSelection GetSelectedColor() { return m_SelectedColor; }

	int GetSelectedResourceIndex()
	{
		if (!m_SelectedColor)
			return -1;
		return m_SelectedColor.GetResourceIndex();
	}

	string GetSelectedColorName()
	{
		return GetPaletteCatalog().GetName(GetSelectedResourceIndex());
	}

	int GetSelectedLayerCount()
	{
		if (!m_SelectedColor || !m_SelectedColor.IsValid())
			return 0;
		return 1;
	}

	int GetCompositionMemberCount()
	{
		return m_aCompositionMembers.Count();
	}

	int GetCompositionMembers(notnull array<ResourceName> outMembers)
	{
		int initialCount = outMembers.Count();
		foreach (ResourceName member : m_aCompositionMembers)
			outMembers.Insert(member);
		return outMembers.Count() - initialCount;
	}

	protected bool IsActivePuff(TW_SmokePuffCarrier puff)
	{
		if (!m_bEmissionRequested || !puff || puff.IsDeleted())
			return false;
		if (m_PuffFlight.RandomHuePerPuff)
			return puff.IsEmitting();
		return puff.GetColorIndex() == GetSelectedResourceIndex();
	}

	ParticleEffectEntity GetActiveEffect()
	{
		if (m_bPhysicsPuffs)
		{
			if (!m_bEmissionRequested)
				return null;
			foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
				if (IsActivePuff(puff))
					return puff.GetVisual();
			return null;
		}
		if (m_aActiveColorIndices.IsEmpty())
			return null;
		array<ParticleEffectEntity> group = GetColorGroup(m_aActiveColorIndices[0]);
		if (!group || group.IsEmpty())
			return null;
		return group[0];
	}

	int GetActiveEffects(notnull array<ParticleEffectEntity> effects)
	{
		int initialCount = effects.Count();
		if (m_bPhysicsPuffs)
		{
			if (m_bEmissionRequested)
				foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
					if (IsActivePuff(puff))
						effects.Insert(puff.GetVisual());
			return effects.Count() - initialCount;
		}
		foreach (int resourceIndex : m_aActiveColorIndices)
		{
			array<ParticleEffectEntity> group = GetColorGroup(resourceIndex);
			if (!group)
				continue;
			foreach (ParticleEffectEntity effect : group)
			{
				if (effect && !effect.IsDeleted())
					effects.Insert(effect);
			}
		}
		return effects.Count() - initialCount;
	}

	int GetActiveResourceIndices(notnull array<int> resourceIndices)
	{
		int initialCount = resourceIndices.Count();
		if (m_bPhysicsPuffs)
		{
			if (m_PuffFlight.RandomHuePerPuff)
			{
				foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
					if (IsActivePuff(puff) && resourceIndices.Find(puff.GetColorIndex()) < 0)
						resourceIndices.Insert(puff.GetColorIndex());
			}
			else if (m_bInitialized && m_bEmissionRequested)
				resourceIndices.Insert(GetSelectedResourceIndex());
			return resourceIndices.Count() - initialCount;
		}
		foreach (int resourceIndex : m_aActiveColorIndices)
		{
			if (GetPaletteCatalog().IsValidIndex(resourceIndex))
				resourceIndices.Insert(resourceIndex);
		}
		return resourceIndices.Count() - initialCount;
	}

	int GetDrainingResourceIndices(notnull array<int> resourceIndices)
	{
		int initialCount = resourceIndices.Count();
		if (m_bPhysicsPuffs)
		{
			foreach (TW_SmokePuffCarrier puff : m_aPhysicsPuffs)
			{
				if (!puff || puff.IsDeleted())
					continue;
				int colorIndex = puff.GetColorIndex();
				if (!IsActivePuff(puff) && resourceIndices.Find(colorIndex) < 0)
					resourceIndices.Insert(colorIndex);
			}
			return resourceIndices.Count() - initialCount;
		}
		foreach (int resourceIndex : m_aDrainingColorIndices)
		{
			if (GetPaletteCatalog().IsValidIndex(resourceIndex))
				resourceIndices.Insert(resourceIndex);
		}
		return resourceIndices.Count() - initialCount;
	}

	int GetMaterializedEffectCount()
	{
		if (m_bPhysicsPuffs)
			return m_aPhysicsPuffs.Count();
		int count;
		foreach (int resourceIndex, array<ParticleEffectEntity> group : m_mColorEffects)
		{
			foreach (ParticleEffectEntity effect : group)
			{
				if (effect && !effect.IsDeleted())
					count++;
			}
		}
		return count;
	}

	// Ratio-preserving intensity contract: the requested value becomes master
	// emitter 0's rate and every other emitter is scaled by the same factor
	// relative to its authored rate, so a composed effect keeps its authored
	// balance. Per-emitter absolute control goes through
	// SetFloatEmitterParam(emitterIndex, EmitterParam.BIRTH_RATE, value).
	void SetBirthRate(float birthRate)
	{
		m_fRequestedBirthRate = Math.Max(birthRate, 0.0);
		m_bBirthRateOverridden = true;
		if (!m_bInitialized)
			return;
		RebuildScaledBirthRates(m_fRequestedBirthRate);
		if (m_bEmissionRequested)
			ApplyBirthRatesToActive();
	}

	float GetBirthRate()
	{
		if (m_bInitialized && !m_aBirthRates.IsEmpty())
			return m_aBirthRates[0];
		return m_fRequestedBirthRate;
	}

	float GetEmitterBirthRate(int emitterIndex)
	{
		if (emitterIndex < 0 || emitterIndex >= m_aBirthRates.Count())
			return 0.0;
		return m_aBirthRates[emitterIndex];
	}

	int GetEffectiveBirthRates(notnull array<float> outBirthRates)
	{
		int initialCount = outBirthRates.Count();
		foreach (float birthRate : m_aBirthRates)
			outBirthRates.Insert(birthRate);
		return outBirthRates.Count() - initialCount;
	}

	void GetInitialColorRGB(out int red, out int green, out int blue)
	{
		red = Math.Clamp(m_iInitialRed, 0, 255);
		green = Math.Clamp(m_iInitialGreen, 0, 255);
		blue = Math.Clamp(m_iInitialBlue, 0, 255);
	}

#ifdef WORKBENCH
	int GetWorkbenchMarkerColor()
	{
		TW_StaticSmokeSelection selection = TW_StaticSmokePalette.SelectClosest(
			m_iInitialRed,
			m_iInitialGreen,
			m_iInitialBlue, GetPaletteDefinition()
		);
		if (!selection)
			return Color.WHITE;
		int red;
		int green;
		int blue;
		selection.GetResolvedRGB(red, green, blue);
		return Color.FromRGBA(red, green, blue, 255).PackToInt();
	}
#endif

	bool SetFloatEmitterParam(int emitterIndex, EmitterParam param, float value)
	{
		if (param == EmitterParam.BIRTH_RATE)
		{
			// Before initialization the per-emitter rate table does not exist
			// yet; only the legacy emitter-0 request can be recorded.
			if (!m_bInitialized)
			{
				if (emitterIndex != EMITTER_INDEX)
					return false;
				SetBirthRate(value);
				return true;
			}
			if (emitterIndex < 0 || emitterIndex >= m_aBirthRates.Count())
				return false;
			m_aBirthRates[emitterIndex] = Math.Max(value, 0.0);
			m_bBirthRateOverridden = true;
			if (m_bEmissionRequested)
				ApplyBirthRatesToActive();
			return true;
		}
		if (!CanWriteParam(emitterIndex, param))
			return false;
		TW_SmokeEmitterOverride entry = FindOrCreateOverride(emitterIndex, param);
		entry.SetFloat(emitterIndex, param, value);
		ApplyOverrideToRuntime(entry);
		return true;
	}

	bool SetIntegerEmitterParam(int emitterIndex, EmitterParam param, int value)
	{
		if (!CanWriteParam(emitterIndex, param))
			return false;
		TW_SmokeEmitterOverride entry = FindOrCreateOverride(emitterIndex, param);
		entry.SetInteger(emitterIndex, param, value);
		ApplyOverrideToRuntime(entry);
		return true;
	}

	bool SetBooleanEmitterParam(int emitterIndex, EmitterParam param, bool value)
	{
		if (!CanWriteParam(emitterIndex, param))
			return false;
		TW_SmokeEmitterOverride entry = FindOrCreateOverride(emitterIndex, param);
		entry.SetBoolean(emitterIndex, param, value);
		ApplyOverrideToRuntime(entry);
		return true;
	}

	bool SetVectorEmitterParam(int emitterIndex, EmitterParam param, vector value)
	{
		if (!CanWriteParam(emitterIndex, param))
			return false;
		TW_SmokeEmitterOverride entry = FindOrCreateOverride(emitterIndex, param);
		entry.SetVector(emitterIndex, param, value);
		ApplyOverrideToRuntime(entry);
		return true;
	}

	bool SetBirthRateRandom(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.BIRTH_RATE_RND, value);
	}

	bool SetLifetime(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.LIFETIME, value);
	}

	bool SetLifetimeRandom(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.LIFETIME_RND, value);
	}

	bool SetSize(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.SIZE, value);
	}

	bool SetSizeRandom(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.SIZE_RND, value);
	}

	bool SetVelocity(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.VELOCITY, value);
	}

	bool SetVelocityRandom(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.VELOCITY_RND, value);
	}

	bool SetWind(bool enabled)
	{
		return SetBooleanEmitterParam(EMITTER_INDEX, EmitterParam.WIND, enabled);
	}

	bool SetLocalTransform(bool enabled)
	{
		return SetBooleanEmitterParam(EMITTER_INDEX, EmitterParam.LOCAL_TRANSFORM, enabled);
	}

	bool SetRepeat(bool enabled)
	{
		return SetBooleanEmitterParam(EMITTER_INDEX, EmitterParam.REPEAT, enabled);
	}

	bool SetGravityScale(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.GRAVITY_SCALE, value);
	}

	bool SetAirResistance(float value)
	{
		return SetFloatEmitterParam(EMITTER_INDEX, EmitterParam.AIR_RESISTANCE, value);
	}

	bool SetShapeSize(vector value)
	{
		return SetVectorEmitterParam(EMITTER_INDEX, EmitterParam.SHAPE_SIZE, value);
	}

	bool SetEmissionOffset(vector value)
	{
		return SetVectorEmitterParam(EMITTER_INDEX, EmitterParam.EMITOFFSET, value);
	}

	bool SetConeAngle(vector value)
	{
		return SetVectorEmitterParam(EMITTER_INDEX, EmitterParam.CONEANGLE, value);
	}

	protected void InitializeEffect()
	{
		if (m_bInitialized || !m_Owner || m_Owner.IsDeleted())
			return;

		if (!ResolveComposition())
			return;

		// Resolve against the latest snapshot before any effects are spawned.
		if (!SetPaletteDefinition(GetPaletteDefinition()))
		{
			PrintFormat(
				"TW_SMOKE event=initialization_failed reason=palette_unavailable definition=%1 action=run_workbench_plugin plugin=\"TastyWax > Generate Chromatic Smoke Palettes\"",
				GetPaletteDefinition(),
				level: LogLevel.ERROR
			);
			return;
		}

		m_bInitialized = true;
		if (m_bBirthRateOverridden)
		{
			RebuildScaledBirthRates(m_fRequestedBirthRate);
		}
		else if (m_ReferenceEmitterSource && m_ReferenceEmitterSource.IsInitialized()
			&& m_ReferenceEmitterSource.GetCompositionMemberCount()
				== m_aCompositionMembers.Count())
		{
			m_aBirthRates = {};
			m_ReferenceEmitterSource.GetEffectiveBirthRates(m_aBirthRates);
		}
		else
		{
			m_aBirthRates = {};
			foreach (TW_SmokeProfileSnapshot slotSnapshot : m_aSlotSnapshots)
				m_aBirthRates.Insert(slotSnapshot.GetBirthRate());
		}

		if (m_bEmissionRequested)
			ActivateSelectedColor();
	}

	// Resolves the authored composition into member resources plus one
	// captured runtime profile per slot. The array attribute wins; the legacy
	// single reference is a one-member composition.
	protected bool ResolveComposition()
	{
		m_aCompositionMembers = {};
		m_aSlotSnapshots = {};

		ref array<ResourceName> members = {};
		if (m_aReferenceParticleEffects)
		{
			foreach (ResourceName authoredMember : m_aReferenceParticleEffects)
			{
				if (!authoredMember.IsEmpty())
					members.Insert(authoredMember);
			}
		}
		if (members.IsEmpty() && !m_rReferenceParticleEffect.IsEmpty())
			members.Insert(m_rReferenceParticleEffect);
		if (members.IsEmpty())
		{
			Print("TW_SMOKE event=initialization_failed reason=no_members", LogLevel.ERROR);
			return false;
		}

		for (int slot = 0; slot < members.Count(); slot++)
		{
			TW_SmokeProfileSnapshot snapshot = ResolveSlotSnapshot(members[slot], slot);
			if (!snapshot || !snapshot.IsValid())
			{
				PrintFormat(
					"TW_SMOKE event=initialization_failed reason=profile_missing slot=%1 member=%2",
					slot,
					members[slot],
					level: LogLevel.ERROR
				);
				m_aCompositionMembers = {};
				m_aSlotSnapshots = {};
				return false;
			}
			m_aCompositionMembers.Insert(members[slot]);
			m_aSlotSnapshots.Insert(snapshot);
		}
		return true;
	}

	protected TW_SmokeProfileSnapshot ResolveSlotSnapshot(ResourceName member, int slot)
	{
		// Slot 0 honors an injected snapshot (SetProfileSnapshot) and
		// reference-source chaining when it matches the member resource.
		if (slot == 0)
		{
			TW_SmokeProfileSnapshot primary = GetOrCreateProfileSnapshot();
			if (primary && primary.GetSourceParticleEffect() == member)
				return primary;
		}
		if (!m_Owner || !m_Owner.GetWorld())
			return null;
		return TW_SmokeProfileCache.GetOrCreate(member, m_Owner.GetWorld());
	}

	protected bool ActivateSelectedColor()
	{
		if (!m_bInitialized || !m_SelectedColor || !m_SelectedColor.IsValid())
			return false;
		return TransitionToSelection(m_SelectedColor);
	}

	protected bool TransitionToSelection(
		notnull TW_StaticSmokeSelection selection)
	{
		if (!m_bInitialized || !selection.IsValid())
			return false;
		if (m_bPhysicsPuffs)
		{
			if (!m_PuffResource)
				m_PuffResource = Resource.Load("{D75A216CCE820301}Prefabs/Parts/TW_SmokePuffCarrier.et");
			if (!m_PuffResource || !m_PuffResource.IsValid())
				return false;
			m_SelectedColor = selection;
			while (m_aPuffBirthBudgets.Count() < m_aCompositionMembers.Count())
			{
				m_aPuffBirthBudgets.Insert(0.0);
				m_aPuffBirthRates.Insert(0.0);
				SeedPuffBirthSlot(m_aPuffBirthBudgets.Count() - 1);
			}
			m_Owner.SetFlags(EntityFlags.ACTIVE);
			SetEventMask(m_Owner, EntityEvent.FRAME);
			return true;
		}

		int resourceIndex = selection.GetResourceIndex();
		array<ParticleEffectEntity> group =
			GetOrSpawnColorEffectGroup(resourceIndex);
		if (!group)
			return false;

		foreach (int activeIndex : m_aActiveColorIndices)
		{
			if (activeIndex == resourceIndex)
				continue;
			StopColorGroup(activeIndex);
		}

		int draining = m_aDrainingColorIndices.Find(resourceIndex);
		if (draining >= 0)
			m_aDrainingColorIndices.Remove(draining);
		for (int slot = 0; slot < group.Count(); slot++)
		{
			ParticleEffectEntity effect = group[slot];
			if (!effect || effect.IsDeleted())
				continue;
			if (draining >= 0 && !m_bUseFrameEvent)
				effect.SetUseFrameEvent(false);
			// Restarting a native STOPPING_EMISSION effect restores resource
			// defaults. Do that before replaying the profile, then resume from
			// PAUSED so Play cannot overwrite the restored rate and Repeat.
			effect.Play();
			effect.Pause();
			Particles particles = effect.GetParticles();
			if (!particles)
				continue;
			int emitterOffset = GetColorEmitterOffset(resourceIndex, slot);
			m_aSlotSnapshots[slot].Apply(particles, emitterOffset);
			ApplyOverridesToSlot(particles, slot, emitterOffset);
			ApplySlotBirthRates(particles, slot, emitterOffset);
			// The native stop state suppresses velocity-driven births as well.
			// Play resumes a paused new effect or an effect being reactivated.
			effect.Play();
		}
		m_aActiveColorIndices.Clear();
		m_aActiveColorIndices.Insert(resourceIndex);
		m_SelectedColor = selection;

		if (!m_aDrainingColorIndices.IsEmpty() || HasFiniteActiveEffects())
			ScheduleDrainCleanup();
		return true;
	}

	protected array<ParticleEffectEntity> GetColorGroup(int resourceIndex)
	{
		array<ParticleEffectEntity> group;
		if (!m_mColorEffects.Find(resourceIndex, group))
			return null;
		return group;
	}

	protected array<ParticleEffectEntity> GetOrSpawnColorEffectGroup(
		int resourceIndex)
	{
		if (!GetPaletteCatalog().IsValidIndex(resourceIndex)
			|| m_aCompositionMembers.IsEmpty())
			return null;

		int memberCount = m_aCompositionMembers.Count();
		array<ParticleEffectEntity> cached = GetColorGroup(resourceIndex);
		ref array<ParticleEffectEntity> group;
		if (!cached)
		{
			group = {};
			group.Resize(memberCount);
		}

		for (int slot = 0; slot < memberCount; slot++)
		{
			// Dedicated servers intentionally omit visual-only emitters. Keep
			// their slots so overrides still address the same composition member.
			if (m_aSlotSnapshots[slot].GetEmitterCount() == 0)
				continue;
			if (cached && cached[slot] && !cached[slot].IsDeleted())
				continue;

			// Keep the cached group intact until every missing member is ready.
			if (!group)
			{
				group = {};
				group.Copy(cached);
			}
			group[slot] = SpawnColorMember(resourceIndex, slot);
			if (!group[slot])
			{
				for (int i = 0; i < slot; i++)
					if (!cached || group[i] != cached[i])
						DeleteEffect(group[i]);
				return null;
			}
		}
		if (!group)
			return cached;
		m_mColorEffects.Set(resourceIndex, group);
		return group;
	}

	protected ParticleEffectEntity SpawnColorMember(int resourceIndex, int slot)
	{
		ResourceName resource = TW_ChromaticSmokeGeneratedResources.GetEffectResourceFromCatalog(
			m_aCompositionMembers[slot], resourceIndex, GetPaletteCatalog());
		ParticleEffectEntity effect = SpawnEffect(resource);
		if (!effect)
		{
			PrintFormat(
				"TW_SMOKE event=initialization_failed reason=static_color_missing index=%1 slot=%2 member=%3 expected=%4 action=run_workbench_plugin plugin=\"TastyWax > Generate Chromatic Smoke Palettes\"",
				resourceIndex, slot, m_aCompositionMembers[slot], resource, level: LogLevel.ERROR);
			return null;
		}

		Particles particles = effect.GetParticles();
		int expected = m_aSlotSnapshots[slot].GetEmitterCount();
		int effectColors = TW_ChromaticSmokeGeneratedResources.GetEffectColorCount(
			resourceIndex, GetPaletteCatalog().GetResourceCount());
		if (!particles || particles.GetNumEmitters() != expected * effectColors)
		{
			PrintFormat(
				"TW_SMOKE event=initialization_failed reason=swatch_emitters_differ_from_master resource=%1 masterEmitters=%2 action=run_workbench_plugin plugin=\"TastyWax > Generate Chromatic Smoke Palettes\"",
				resource, expected, level: LogLevel.ERROR);
			DeleteEffect(effect);
			return null;
		}
		ZeroEffectBirthRates(effect);
		return effect;
	}

	protected ParticleEffectEntity SpawnEffect(ResourceName effectPath)
	{
		if (!m_Owner || !m_Owner.GetWorld() || effectPath.IsEmpty())
			return null;

		ParticleEffectEntitySpawnParams spawnParams =
			new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = m_Owner.GetWorld();
		spawnParams.Parent = m_Owner;
		spawnParams.TransformMode = ETransformMode.LOCAL;
		Math3D.MatrixIdentity4(spawnParams.Transform);
		spawnParams.PivotID = -1;
		spawnParams.AutoTransform = true;
		spawnParams.PlayOnSpawn = false;
		spawnParams.PlayOnHeadlessClient = m_bPlayOnHeadlessClient;
		spawnParams.UseFrameEvent = m_bUseFrameEvent;
		spawnParams.DeleteWhenStopped = false;
		spawnParams.UseParentAsVelocitySource = m_bUseParentAsVelocitySource;

		ParticleEffectEntity effect =
			ParticleEffectEntity.SpawnParticleEffect(effectPath, spawnParams);
		if (!effect)
			return null;
		effect.SetDeleteWhenStopped(false);
		// Play materializes Particles; pause before returning to the engine.
		// BirthRateVel is baked and cannot be suppressed with BIRTH_RATE=0.
		effect.Play();
		effect.Pause();
		return effect;
	}

	protected void StopActiveEffects()
	{
		foreach (int resourceIndex : m_aActiveColorIndices)
			StopColorGroup(resourceIndex);
		m_aActiveColorIndices.Clear();
		if (!m_aDrainingColorIndices.IsEmpty())
			ScheduleDrainCleanup();
	}

	protected void ApplyBirthRatesToActive()
	{
		foreach (int resourceIndex : m_aActiveColorIndices)
		{
			array<ParticleEffectEntity> group = GetColorGroup(resourceIndex);
			if (!group)
				continue;
			for (int slot = 0; slot < group.Count(); slot++)
			{
				ParticleEffectEntity effect = group[slot];
				if (effect && !effect.IsDeleted() && effect.GetParticles())
					ApplySlotBirthRates(effect.GetParticles(), slot,
						GetColorEmitterOffset(resourceIndex, slot));
			}
		}
	}

	protected void StopColorGroup(int resourceIndex)
	{
		array<ParticleEffectEntity> group = GetColorGroup(resourceIndex);
		if (!group)
			return;
		foreach (ParticleEffectEntity effect : group)
		{
			if (!effect || effect.IsDeleted())
				continue;
			ZeroEffectBirthRates(effect);
			// Without frame updates a stopped emitter can retain its last particle count.
			if (!m_bUseFrameEvent)
				effect.SetUseFrameEvent(true);
			effect.StopEmission();
		}
		MarkEffectDraining(resourceIndex);
	}

	protected void ZeroEffectBirthRates(ParticleEffectEntity effect)
	{
		if (!effect || effect.IsDeleted())
			return;
		Particles particles = effect.GetParticles();
		if (!particles)
			return;
		for (int emitterIndex = 0; emitterIndex < particles.GetNumEmitters(); emitterIndex++)
			particles.SetParam(emitterIndex, EmitterParam.BIRTH_RATE, 0.0);
	}

	// First emitter of a color's copy of the member inside its generated effect.
	protected int GetColorEmitterOffset(int resourceIndex, int slot)
	{
		return TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(
			resourceIndex, m_aSlotSnapshots[slot].GetEmitterCount());
	}

	// The slot rate drives the swatch emitter. The member's other emitters
	// keep their authored share of it, as SetBirthRate does across slots.
	protected void ApplySlotBirthRates(notnull Particles particles, int slot,
		int emitterOffset)
	{
		float slotRate = GetEmitterBirthRate(slot);
		TW_SmokeProfileSnapshot snapshot = m_aSlotSnapshots[slot];
		float authoredSlotRate = snapshot.GetEmitterBirthRate(SWATCH_EMITTER_INDEX);
		for (int emitterIndex = 0; emitterIndex < snapshot.GetEmitterCount(); emitterIndex++)
		{
			float birthRate = snapshot.GetEmitterBirthRate(emitterIndex);
			if (emitterIndex == SWATCH_EMITTER_INDEX)
				birthRate = slotRate;
			else if (authoredSlotRate > 0.0)
				birthRate *= slotRate / authoredSlotRate;
			particles.SetParam(emitterOffset + emitterIndex, EmitterParam.BIRTH_RATE, birthRate);
		}
	}

	protected void RebuildScaledBirthRates(float emitterZeroRate)
	{
		m_aBirthRates = {};
		foreach (TW_SmokeProfileSnapshot slotSnapshot : m_aSlotSnapshots)
			m_aBirthRates.Insert(slotSnapshot.GetBirthRate());
		if (m_aBirthRates.IsEmpty())
		{
			m_aBirthRates.Insert(Math.Max(emitterZeroRate, 0.0));
			return;
		}
		float authoredZeroRate = m_aBirthRates[0];
		if (authoredZeroRate > 0.0)
		{
			float factor = Math.Max(emitterZeroRate, 0.0) / authoredZeroRate;
			for (int slot = 0; slot < m_aBirthRates.Count(); slot++)
				m_aBirthRates[slot] = m_aBirthRates[slot] * factor;
			return;
		}
		// An authored zero on emitter 0 leaves no ratio to preserve; the
		// request applies to emitter 0 alone.
		m_aBirthRates[0] = Math.Max(emitterZeroRate, 0.0);
	}

	protected bool CanWriteParam(int emitterIndex, EmitterParam param)
	{
		if (emitterIndex < 0)
			return false;
		// The capability registry is the authority on runtime-writable
		// parameters; anything it does not know (read-only counters, curve
		// data, unverified mappings) is rejected instead of assumed writable.
		if (!TW_SmokeParameterRegistry.IsRuntimeWritable(param))
			return false;
		// The emitter index addresses a member slot. Before initialization the
		// composition is not resolved yet; stored overrides only ever apply to
		// valid slots.
		if (m_bInitialized && emitterIndex >= m_aCompositionMembers.Count())
			return false;
		return true;
	}

	protected TW_SmokeEmitterOverride FindOrCreateOverride(
		int emitterIndex,
		EmitterParam param)
	{
		foreach (TW_SmokeEmitterOverride existing : m_aOverrides)
		{
			if (existing.Matches(emitterIndex, param))
				return existing;
		}
		TW_SmokeEmitterOverride created = new TW_SmokeEmitterOverride();
		m_aOverrides.Insert(created);
		return created;
	}

	protected void ApplyOverrideToRuntime(
		notnull TW_SmokeEmitterOverride entry)
	{
		int slot = entry.GetEmitterIndex();
		foreach (int resourceIndex : m_aActiveColorIndices)
		{
			array<ParticleEffectEntity> group = GetColorGroup(resourceIndex);
			if (!group || slot < 0 || slot >= group.Count())
				continue;
			ParticleEffectEntity effect = group[slot];
			if (!effect || effect.IsDeleted())
				continue;
			Particles particles = effect.GetParticles();
			if (particles)
				entry.ApplyTo(particles, GetColorEmitterOffset(resourceIndex, slot) + SWATCH_EMITTER_INDEX);
		}
	}

	protected void ApplyOverridesToSlot(notnull Particles particles, int slot,
		int emitterOffset)
	{
		foreach (TW_SmokeEmitterOverride entry : m_aOverrides)
		{
			if (entry.GetEmitterIndex() == slot)
				entry.ApplyTo(particles, emitterOffset + SWATCH_EMITTER_INDEX);
		}
	}

	protected void MarkEffectDraining(int resourceIndex)
	{
		if (!GetPaletteCatalog().IsValidIndex(resourceIndex))
			return;
		if (m_aDrainingColorIndices.Find(resourceIndex) < 0)
			m_aDrainingColorIndices.Insert(resourceIndex);
	}

	protected void ScheduleDrainCleanup()
	{
		if (!GetGame() || (m_aDrainingColorIndices.IsEmpty() && !HasFiniteActiveEffects())
			|| m_bDrainCleanupScheduled)
			return;
		m_bDrainCleanupScheduled = true;
		GetGame().GetCallqueue().CallLater(
			CleanupDrainedEffects,
			250,
			false
		);
	}

	protected void CleanupDrainedEffects()
	{
		m_bDrainCleanupScheduled = false;
		// Finite members finish through their native Repeat/EmittingTime and
		// lifetime curves. Release their group once every layer has stopped.
		for (int active = m_aActiveColorIndices.Count() - 1; active >= 0; active--)
		{
			int activeColor = m_aActiveColorIndices[active];
			array<ParticleEffectEntity> activeGroup = GetColorGroup(activeColor);
			bool finished = true;
			if (activeGroup)
				foreach (ParticleEffectEntity activeEffect : activeGroup)
					if (activeEffect && !activeEffect.IsDeleted() && activeEffect.GetState() != EParticleEffectState.STOPPED)
						finished = false;
			if (!finished)
				continue;
			m_aActiveColorIndices.Remove(active);
			MarkEffectDraining(activeColor);
			if (m_aActiveColorIndices.IsEmpty())
				m_bEmissionRequested = false;
		}
		for (int drainingIndex = m_aDrainingColorIndices.Count() - 1; drainingIndex >= 0; drainingIndex--)
		{
			int resourceIndex = m_aDrainingColorIndices[drainingIndex];
			if (m_aActiveColorIndices.Find(resourceIndex) >= 0)
			{
				m_aDrainingColorIndices.Remove(drainingIndex);
				continue;
			}

			array<ParticleEffectEntity> group = GetColorGroup(resourceIndex);
			if (!group)
			{
				m_aDrainingColorIndices.Remove(drainingIndex);
				continue;
			}

			bool hasParticles = false;
			foreach (ParticleEffectEntity effect : group)
			{
				if (!effect || effect.IsDeleted())
					continue;
				Particles particles = effect.GetParticles();
				if (particles && particles.GetNumParticles() > 0)
				{
					hasParticles = true;
					break;
				}
			}
			if (hasParticles)
				continue;

			foreach (ParticleEffectEntity drained : group)
				DeleteEffect(drained);
			m_mColorEffects.Remove(resourceIndex);
			m_aDrainingColorIndices.Remove(drainingIndex);
		}

		if (!m_aDrainingColorIndices.IsEmpty() || HasFiniteActiveEffects())
			ScheduleDrainCleanup();
	}

	protected bool HasFiniteActiveEffects()
	{
		foreach (int colorIndex : m_aActiveColorIndices)
		{
			array<ParticleEffectEntity> group = GetColorGroup(colorIndex);
			if (!group)
				continue;
			foreach (int slot, ParticleEffectEntity effect : group)
			{
				if (!effect || effect.IsDeleted() || !effect.GetParticles())
					continue;
				bool repeat;
				effect.GetParticles().GetParam(GetColorEmitterOffset(colorIndex, slot) + SWATCH_EMITTER_INDEX,
					EmitterParam.REPEAT, repeat);
				if (!repeat)
					return true;
			}
		}
		return false;
	}

	protected void DeleteEffect(ParticleEffectEntity effect)
	{
		if (effect && !effect.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(effect);
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bPhysicsPuffs || !m_bInitialized)
			return;
		for (int index = m_aPhysicsPuffs.Count() - 1; index >= 0; index--)
		{
			TW_SmokePuffCarrier puff = m_aPhysicsPuffs[index];
			if (puff && !puff.IsDeleted() && puff.Tick(timeSlice))
				continue;
			if (puff && !puff.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(puff);
			m_aPhysicsPuffs.Remove(index);
		}
		if (!m_bEmissionRequested)
		{
			if (m_aPhysicsPuffs.IsEmpty())
				ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}
		int colorIndex = GetSelectedResourceIndex();
		int capacity = Math.Clamp(m_iMaxPhysicsPuffs, 1, 256);
		for (int slot = 0; slot < m_aCompositionMembers.Count(); slot++)
		{
			int emittingCount;
			foreach (TW_SmokePuffCarrier live : m_aPhysicsPuffs)
				if (live.GetSlot() == slot && live.IsEmitting() && (m_PuffFlight.RandomHuePerPuff || live.GetColorIndex() == colorIndex))
					emittingCount++;
			if (Math.Max(0.0, m_PuffFlight.PuffsPerSecond) + Math.Max(0.0, m_PuffFlight.PuffsPerSecondRandom) <= 0.0)
			{
				m_aPuffBirthBudgets[slot] = 0.0;
				continue;
			}
			if (m_aPuffBirthRates[slot] <= 0.0)
				m_aPuffBirthRates[slot] = DrawPuffBirthRate();
			m_aPuffBirthBudgets[slot] = Math.Min(m_aPuffBirthBudgets[slot] + m_aPuffBirthRates[slot] * timeSlice, capacity);
			while (m_aPuffBirthBudgets[slot] >= 1.0 && emittingCount < capacity)
			{
				m_aPuffBirthBudgets[slot] = m_aPuffBirthBudgets[slot] - 1.0;
				m_aPuffBirthRates[slot] = DrawPuffBirthRate();
				if (!SpawnPhysicsPuff(slot, colorIndex))
				{
					StopEmission();
					return;
				}
				emittingCount++;
			}
		}
	}

	// Puffs per second for one launch interval: the base rate plus a random share of the random rate.
	protected float DrawPuffBirthRate()
	{
		return Math.Max(0.0, m_PuffFlight.PuffsPerSecond)
			+ Math.RandomFloat01() * Math.Max(0.0, m_PuffFlight.PuffsPerSecondRandom);
	}

	// A random start point in the first interval keeps members and sources from launching together.
	protected void SeedPuffBirthSlot(int slot)
	{
		m_aPuffBirthBudgets[slot] = Math.RandomFloat01();
		m_aPuffBirthRates[slot] = DrawPuffBirthRate();
	}

	protected bool SpawnPhysicsPuff(int slot, int colorIndex)
	{
		if (m_PuffFlight.RandomHuePerPuff)
		{
			TW_StaticSmokePaletteDefinition definition = GetPaletteCatalog().GetDefinition();
			int variant = definition.GetVariantIndexForResource(colorIndex);
			if (variant >= 0)
				colorIndex = definition.GetResourceIndex(variant, Math.RandomInt(0, definition.GetVariantHueCount(variant)));
		}
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		m_Owner.GetWorldTransform(spawn.Transform);
		TW_SmokePuffCarrier puff = TW_SmokePuffCarrier.Cast(
			GetGame().SpawnEntityPrefabLocal(m_PuffResource, m_Owner.GetWorld(), spawn));
		if (!puff)
			return false;
		ResourceName resource = TW_ChromaticSmokeGeneratedResources.GetEffectResourceFromCatalog(m_aCompositionMembers[slot], colorIndex, GetPaletteCatalog());
		if (!puff.Initialize(resource, m_aSlotSnapshots[slot], m_aOverrides, slot,
			colorIndex, m_PuffFlight, m_fPuffCollisionRadius, m_fPuffBounce,
			m_bPuffCollisionsEnabled, m_vPuffEmissionAngles))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(puff);
			return false;
		}
		puff.DisableEmitters(m_aDisabledPuffEmitters);
		if (m_fPuffLightRadius > 0.0)
		{
			int red;
			int green;
			int blue;
			GetPaletteCatalog().GetRGB255(colorIndex, red, green, blue);
			puff.AttachLight(Vector(red, green, blue) * (1.0 / 255.0), m_fPuffLightRadius, m_fPuffLightLV);
		}
		m_aPhysicsPuffs.Insert(puff);
		m_iPuffsSpawned++;
		return true;
	}
}
