[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Optional local anchor model and winch audio at a deployment point. Audio needs SoundComponent and SignalsManagerComponent. Empty model/events draw and play nothing.")]
class PM_AnchorPresentationComponentClass : ScriptComponentClass {}

//! Cosmetic only. The assembly supplies replicated operation state and the fixed cable endpoint.
class PM_AnchorPresentationComponent : ScriptComponent
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Optional anchor mesh. Rendered locally with no rigid body, collision or replicated entity. Empty draws none.", "xob", category: "Anchor model")]
	protected ResourceName m_AnchorModel;
	[Attribute("0 0 0", UIWidgets.EditBox, "Deployed model offset from the cable endpoint in world space, in metres.", category: "Anchor model")]
	protected vector m_vDeployedOffset;
	[Attribute("0 0 0", UIWidgets.EditBox, "Deployed model yaw, pitch and roll in world space, in degrees.", category: "Anchor model")]
	protected vector m_vDeployedAngles;
	[Attribute("0", UIWidgets.CheckBox, "Play the contacted ocean game material's water-entry collision effect once when a lowering anchor crosses the water. Late join and retrieval do not replay entry.", category: "Anchor model")]
	protected bool m_bWaterEntrySplash;

	[Attribute("6", UIWidgets.Slider, "Maximum audible distance in metres from this anchor's cable exit. Set to the boat's length. The inherited falloff scales with this range; zero mutes both operations.", params: "0 1000 0.1", category: "Winch audio")]
	protected float m_fSoundRange;
	[Attribute("1", UIWidgets.Slider, "Volume for both lowering and weighing, relative to the authored mix. 1 keeps that mix, 0.5 halves its amplitude, and 0 mutes.", params: "0 1 0.01", category: "Winch audio")]
	protected float m_fSoundVolume;

	[Attribute("", UIWidgets.EditBox, "Event from this point's SoundComponent Filenames. Plays only during timed deployment, never during the command hold. Empty is silent.", category: "Winch audio preset")]
	protected string m_sDeploySound;
	[Attribute("", UIWidgets.EditBox, "Event from this point's SoundComponent Filenames. Plays only during timed retrieval. Empty is silent.", category: "Winch audio preset")]
	protected string m_sWeighSound;
	[Attribute(uiwidget: UIWidgets.CurveDialog, desc: "Advanced prefab override. X is distance divided by Sound Range; Y is linear amplitude. The shared preset is only 3% at half range and silent at the limit.", params: "type=Linear, ends=OpenFlat, paramRange=0 1 fixed, valueRange=0 1 fixed", category: "Winch audio preset")]
	protected ref CurveFloat m_SoundFalloff;
	[Attribute("AnchorVolume", UIWidgets.EditBox, "Audio-project gain signal, updated throughout playback with Sound Volume multiplied by distance falloff. The project must connect it to dynamic gain and use flat native attenuation across the supported 1000 m range.", category: "Winch audio preset")]
	protected string m_sVolumeSignal;
	[Attribute("0 0 0", UIWidgets.EditBox, "Sound source offset from the deployment point in local metres. Follows the boat throughout playback.", category: "Winch audio preset")]
	protected vector m_vSoundOffset;
	[Attribute("0.15", UIWidgets.EditBox, "Advanced prefab override: sound fade-out in seconds when the operation finishes or is interrupted. Zero stops immediately.", params: "0 inf", category: "Winch audio preset")]
	protected float m_fSoundFadeOut;

	protected IEntity m_Model;
	protected ref Resource m_ModelResource;
	protected ResourceName m_ModelName;
	protected SoundComponent m_Sound;
	protected SignalsManagerComponent m_SoundSignals;
	protected AudioHandle m_AudioHandle = AudioHandle.Invalid;
	protected PM_EAnchorOperation m_ePlayingOperation;
	protected float m_fSoundRetry;
	protected int m_iVolumeSignal = -1;
	protected bool m_bSoundSignalChecked;
	protected IEntity m_CableHead;
	protected PM_LocalRopeComponent m_Cable;
	protected bool m_bCableReleased;
	protected float m_fFrameSeconds;
	protected float m_fCableReleasedAt;
	protected bool m_bHasWaterSample;
	protected vector m_vLastWaterSample;
	protected float m_fLastWaterDistance;
	protected PM_EAnchorOperation m_eWaterOperation;
	protected bool m_bWaterEntryPlayed;
	protected bool m_bWaterDeployed;

#ifdef WORKBENCH
	protected bool m_bEditorTransformSet;
	protected vector m_EditorTransform[4];
#endif

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_SoundSignals = SignalsManagerComponent.Cast(owner.FindComponent(SignalsManagerComponent));
		if (m_SoundSignals && !m_sVolumeSignal.IsEmpty())
			m_iVolumeSignal = m_SoundSignals.AddOrFindSignal(m_sVolumeSignal, 0);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
#ifdef WORKBENCH
		if (!SCR_Global.IsEditMode())
			ClearModel();
#endif
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;
		PM_BoatAnchorComponent assembly;
		if (owner.GetParent())
			assembly = PM_BoatAnchorComponent.Cast(owner.GetParent().FindComponent(PM_BoatAnchorComponent));
		bool animated = assembly && assembly.UsesAnimatedAnchorVisuals();
		if (!animated && m_AnchorModel.IsEmpty() && m_sDeploySound.IsEmpty() && m_sWeighSound.IsEmpty())
			return;
		m_Sound = SoundComponent.Cast(owner.FindComponent(SoundComponent));
		if (m_Sound)
			m_Sound.EnableDynamicSimulation(true);
		if (!m_SoundFalloff)
			m_SoundFalloff = new CurveFloat();
		if (m_SoundFalloff.IsEmpty())
		{
			array<float> distances = {0, 0.02, 0.1, 0.25, 0.5, 0.75, 1};
			array<float> gains = {1, 0.65, 0.3, 0.1, 0.03, 0.005, 0};
			m_SoundFalloff.InitSpline(distances, gains, ECurveType.Linear, ECurveEnds.OpenFlat, 0, 1, 0, 1);
		}
		owner.SetFlags(EntityFlags.ACTIVE);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		IEntity parent = owner.GetParent();
		PM_BoatAnchorComponent anchor;
		if (parent)
			anchor = PM_BoatAnchorComponent.Cast(parent.FindComponent(PM_BoatAnchorComponent));
		if (!anchor || !anchor.IsReady())
		{
			HideModel();
			DeleteCable();
			StopSound();
			return;
		}
		m_fFrameSeconds += timeSlice;
		if (anchor.UsesAnimatedAnchorVisuals())
		{
			vector mouth, endpoint;
			float paidLength, deployedFraction;
			bool broken;
			bool valid = anchor.GetAnchorVisualPose(owner, mouth, endpoint, paidLength, deployedFraction, broken);
			UpdateAnimatedCable(owner, anchor, valid, mouth, endpoint, paidLength, broken);
			UpdateAnimatedModel(owner, anchor, valid, mouth, endpoint, deployedFraction, broken, timeSlice);
		}
		else
		{
			DeleteCable();
			UpdateModel(owner, anchor);
		}
		UpdateSound(owner, anchor, timeSlice);
	}

	protected void HideModel()
	{
		if (m_Model)
			m_Model.ClearFlags(EntityFlags.VISIBLE);
		m_bHasWaterSample = false;
	}

	protected void UpdateAnimatedCable(IEntity owner, PM_BoatAnchorComponent anchor, bool valid, vector mouth, vector endpoint, float paidLength, bool broken)
	{
		if (broken)
		{
			if (m_Cable && !m_bCableReleased)
			{
				// Culled cables may have old nodes; release from the latest pinned pose.
				m_Cable.SnapToCatenary(m_CableHead);
				m_Cable.ReleaseTail();
				m_bCableReleased = true;
				m_fCableReleasedAt = m_fFrameSeconds;
			}
			float linger = anchor.GetAnchorSnappedRopeLinger();
			if (!anchor.IsDeployed() || (linger > 0 && m_fFrameSeconds - m_fCableReleasedAt >= linger))
				DeleteCable();
			return;
		}
		bool visible = valid && (anchor.IsDeployed() || anchor.IsAnchorVisualLowering()) && paidLength > 0.01 && vector.DistanceSq(mouth, endpoint) > 0.0001;
		if (!visible || anchor.GetAnchorRopePrefab().IsEmpty())
		{
			DeleteCable();
			return;
		}
		if (m_bCableReleased)
			DeleteCable();
		if (!m_CableHead)
		{
			Resource prefab = Resource.Load(anchor.GetAnchorRopePrefab());
			if (!prefab || !prefab.IsValid())
				return;
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			Math3D.MatrixIdentity4(params.Transform);
			params.Transform[3] = endpoint;
			m_CableHead = GetGame().SpawnEntityPrefabLocal(prefab, owner.GetWorld(), params);
			if (m_CableHead)
				m_Cable = PM_LocalRopeComponent.Cast(m_CableHead.FindComponent(PhysicsRopeComponent));
			if (!m_Cable)
			{
				DeleteCable();
				return;
			}
			m_Cable.SetBreakTension(-1);
			m_Cable.SetCableMaterial(anchor.GetAnchorCableMaterial());
			m_Cable.PinTailAtOffset(owner, owner.CoordToLocal(mouth));
			m_Cable.SetLength(Math.Max(0.01, paidLength), 0);
			m_Cable.SnapToCatenary(m_CableHead);
		}
		m_CableHead.SetOrigin(endpoint);
		m_Cable.PinTailAtOffset(owner, owner.CoordToLocal(mouth));
		m_Cable.RefreshPinnedVisuals(endpoint, mouth, paidLength);
	}

	protected void DeleteCable()
	{
		if (m_CableHead && !m_CableHead.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_CableHead);
		m_CableHead = null;
		m_Cable = null;
		m_bCableReleased = false;
	}

	protected bool EnsureModel(IEntity owner)
	{
		if (m_ModelName != m_AnchorModel)
		{
			ClearModel();
			m_ModelName = m_AnchorModel;
			if (!m_AnchorModel.IsEmpty())
				m_ModelResource = Resource.Load(m_AnchorModel);
		}
		if (!m_ModelResource || !m_ModelResource.IsValid())
			return false;
		if (!m_Model || m_Model.IsDeleted())
		{
			VObject object = m_ModelResource.GetResource().ToVObject();
			if (!object)
				return false;
			m_Model = GetGame().SpawnEntity(GenericEntity, owner.GetWorld());
			if (m_Model)
			{
				m_Model.SetObject(object, "");
				m_Model.ClearFlags(EntityFlags.TRACEABLE | EntityFlags.ACTIVE);
#ifdef WORKBENCH
				m_bEditorTransformSet = false;
#endif
			}
		}
		return m_Model && !m_Model.IsDeleted();
	}

	protected void ClearModel()
	{
		if (m_Model && !m_Model.IsDeleted())
			delete m_Model;
		m_Model = null;
		m_ModelResource = null;
		m_ModelName = "";
#ifdef WORKBENCH
		m_bEditorTransformSet = false;
#endif
	}

	protected void ApplyModelTransform(IEntity owner, vector transform[4])
	{
		float scale = Math.Max(0.01, AnchorModelScale(owner));
		for (int axis = 0; axis < 3; axis++)
			transform[axis] = transform[axis].Normalized() * scale;
		m_Model.SetWorldTransform(transform);
		m_Model.SetFlags(EntityFlags.VISIBLE);
		m_Model.Update();
	}

	//! The anchor owns stowed visibility, pose and scale, because a client resolves every
	//! deployment point of one boat from the first point's own data.
	protected PM_BoatAnchorComponent FindAnchor(IEntity owner)
	{
		if (!owner.GetParent())
			return null;

		return PM_BoatAnchorComponent.Cast(owner.GetParent().FindComponent(PM_BoatAnchorComponent));
	}

	//! An unparented editor point previews its model at the authored defaults.
	protected bool ShowsStowedAnchor(IEntity owner)
	{
		PM_BoatAnchorComponent anchor = FindAnchor(owner);
		return !anchor || anchor.ShowsStowedAnchor();
	}

	protected float AnchorModelScale(IEntity owner)
	{
		PM_BoatAnchorComponent anchor = FindAnchor(owner);
		if (!anchor)
			return 1;

		return anchor.GetAnchorModelScale();
	}

	protected void GetStowedModelTransform(IEntity owner, out vector transform[4])
	{
		vector local[4], pointWorld[4];
		vector angles, offset;
		PM_BoatAnchorComponent anchor = FindAnchor(owner);
		if (anchor)
		{
			angles = anchor.GetStowedAnchorAngles();
			offset = anchor.GetStowedAnchorOffset();
		}

		Math3D.AnglesToMatrix(angles, local);
		local[3] = offset;
		owner.GetWorldTransform(pointWorld);
		pointWorld[3] = PM_BoatAnchorComponent.GetAnchorMouthWorld(owner);
		Math3D.MatrixMultiply4(pointWorld, local, transform);
	}

#ifdef WORKBENCH
	protected void UpdateEditorPreview(IEntity owner)
	{
		if (!SCR_Global.IsEditMode())
			return;
		if (!owner || owner.IsDeleted() || m_AnchorModel.IsEmpty() || !ShowsStowedAnchor(owner))
		{
			ClearModel();
			return;
		}
		// The preview is a local world entity, so editor hiding does not reach it.
		for (IEntity parent = owner; parent; parent = parent.GetParent())
		{
			if (parent.GetFlags() & EntityFlags.VISIBLE)
				continue;
			HideModel();
			m_bEditorTransformSet = false;
			return;
		}
		if (!EnsureModel(owner))
			return;
		vector transform[4];
		GetStowedModelTransform(owner, transform);
		bool changed = !m_bEditorTransformSet;
		for (int row = 0; row < 4; row++)
		{
			if (vector.DistanceSq(transform[row], m_EditorTransform[row]) > 0.00000001)
				changed = true;
		}
		if (!changed)
			return;
		for (int copyRow = 0; copyRow < 4; copyRow++)
			m_EditorTransform[copyRow] = transform[copyRow];
		m_bEditorTransformSet = true;
		ApplyModelTransform(owner, transform);
	}

	override void _WB_OnInit(IEntity owner, inout vector mat[4], IEntitySource src)
	{
		ClearModel();
		UpdateEditorPreview(owner);
	}

	override void _WB_SetTransform(IEntity owner, inout vector mat[4], IEntitySource src)
	{
		UpdateEditorPreview(owner);
	}

	override bool _WB_OnKeyChanged(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (key == "m_AnchorModel")
		{
			ClearModel();
			return false;
		}
		return false;
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		// Ancestor movement must update the preview even while this point is unselected.
		if (!m_AnchorModel.IsEmpty())
			return EEntityFrameUpdateSpecs.CALL_ALWAYS;
		return 0;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		UpdateEditorPreview(owner);
	}

	override void _WB_OnParentChange(IEntity owner, IEntitySource src, IEntitySource prevParentSrc)
	{
		m_bEditorTransformSet = false;
		UpdateEditorPreview(owner);
	}

	override void _WB_OnDelete(IEntity owner, IEntitySource src)
	{
		ClearModel();
	}

	void ~PM_AnchorPresentationComponent()
	{
		ClearModel();
	}
#endif

	protected void UpdateAnimatedModel(IEntity owner, PM_BoatAnchorComponent anchor, bool valid, vector mouth, vector endpoint, float fraction, bool broken, float timeSlice)
	{
		bool stowed = !anchor.IsDeployed() && !anchor.IsAnchorVisualLowering();
		if (!valid || broken || (stowed && !anchor.ShowsStowedAnchor()) || !EnsureModel(owner))
		{
			HideModel();
			return;
		}
		vector stowedWorld[4], deployedWorld[4], transform[4];
		GetStowedModelTransform(owner, stowedWorld);
		Math3D.AnglesToMatrix(m_vDeployedAngles, deployedWorld);
		float stowedRotation[4], deployedRotation[4], rotation[4];
		Math3D.MatrixToQuat(stowedWorld, stowedRotation);
		Math3D.MatrixToQuat(deployedWorld, deployedRotation);
		Math3D.QuatLerp(rotation, stowedRotation, deployedRotation, Math.Clamp(fraction, 0, 1));
		Math3D.QuatNormalize(rotation);
		Math3D.QuatToMatrix(rotation, transform);
		vector stowedOffset = stowedWorld[3] - mouth;
		transform[3] = endpoint + stowedOffset * (1 - fraction) + m_vDeployedOffset * fraction;
		ApplyModelTransform(owner, transform);
		UpdateWaterEntry(owner, anchor, transform, timeSlice);
	}

	//! Initial underwater samples suppress replay for late joins or streamed models.
	protected void UpdateWaterEntry(IEntity owner, PM_BoatAnchorComponent anchor, vector transform[4], float timeSlice)
	{
		PM_EAnchorOperation operation = anchor.GetOperation();
		PM_EAnchorOperation previousOperation = m_eWaterOperation;
		bool freshDeployment = anchor.IsDeployed() && !m_bWaterDeployed;
		m_bWaterDeployed = anchor.IsDeployed();
		if (operation != m_eWaterOperation)
		{
			m_eWaterOperation = operation;
			if (operation == PM_EAnchorOperation.LOWERING)
				m_bWaterEntryPlayed = false;
		}
		if (freshDeployment && previousOperation != PM_EAnchorOperation.LOWERING && operation != PM_EAnchorOperation.LOWERING)
			m_bWaterEntryPlayed = false;
		if (!m_bWaterEntrySplash || !m_Model || timeSlice <= 0)
			return;
		vector mins, maxs;
		m_Model.GetBounds(mins, maxs);
		vector center = (mins + maxs) * 0.5;
		vector extents = (maxs - mins) * 0.5;
		vector bottom = center.Multiply4(transform);
		for (int axis = 0; axis < 3; axis++)
			bottom[1] = bottom[1] - Math.AbsFloat(transform[axis][1]) * extents[axis];
		vector surface, waterTransform[4], waterExtents;
		EWaterSurfaceType type;
		vector probe = Vector(bottom[0], Math.Min(bottom[1], owner.GetWorld().GetOceanBaseHeight()) - 2, bottom[2]);
		if (!ChimeraWorldUtils.TryGetWaterSurface(owner.GetWorld(), probe, surface, type, waterTransform, waterExtents) || type != EWaterSurfaceType.WST_OCEAN)
		{
			m_bHasWaterSample = false;
			return;
		}
		float distance = bottom[1] - surface[1];
		bool entering = operation == PM_EAnchorOperation.LOWERING || freshDeployment;
		if (entering && !m_bHasWaterSample && distance <= 0)
			m_bWaterEntryPlayed = true;
		if (entering && !m_bWaterEntryPlayed && m_bHasWaterSample && m_fLastWaterDistance > 0 && distance <= 0)
		{
			float crossing = Math.Clamp(m_fLastWaterDistance / Math.Max(0.0001, m_fLastWaterDistance - distance), 0, 1);
			vector impact = m_vLastWaterSample + (bottom - m_vLastWaterSample) * crossing;
			impact[1] = surface[1];
			m_bWaterEntryPlayed = true;
			PM_AnchorWaterEntryEffect.Play(owner.GetWorld(), impact);
		}
		m_bHasWaterSample = true;
		m_vLastWaterSample = bottom;
		m_fLastWaterDistance = distance;
	}

	protected void UpdateModel(IEntity owner, PM_BoatAnchorComponent anchor)
	{
		if (m_AnchorModel.IsEmpty())
			return;
		PM_MooringPointComponent point = PM_MooringPointComponent.Cast(owner.FindComponent(PM_MooringPointComponent));
		vector position;
		if ((point && point.IsDestroyed()) || (!anchor.IsDeployed() && !anchor.ShowsStowedAnchor()) || (anchor.IsDeployed() && !anchor.GetAnchorVisualPosition(owner, position)))
		{
			HideModel();
			return;
		}
		if (!EnsureModel(owner))
			return;
		vector transform[4];
		if (anchor.IsDeployed())
		{
			Math3D.AnglesToMatrix(m_vDeployedAngles, transform);
			transform[3] = position + m_vDeployedOffset;
		}
		else
		{
			GetStowedModelTransform(owner, transform);
		}
		ApplyModelTransform(owner, transform);
	}

	protected void UpdateSound(IEntity owner, PM_BoatAnchorComponent anchor, float timeSlice)
	{
		PM_EAnchorOperation operation = anchor.GetOperation();
		if (operation != m_ePlayingOperation)
		{
			StopSound();
			m_ePlayingOperation = operation;
			m_fSoundRetry = 0;
		}
		if (!m_Sound || operation == PM_EAnchorOperation.IDLE || anchor.GetOperationSecondsRemaining() <= 0)
		{
			StopSound();
			return;
		}
		string eventName = m_sWeighSound;
		if (operation == PM_EAnchorOperation.LOWERING)
			eventName = m_sDeploySound;
		if (eventName.IsEmpty() || m_fSoundVolume <= 0 || m_fSoundRange <= 0)
		{
			StopSound();
			return;
		}
		if (!m_bSoundSignalChecked)
		{
			m_bSoundSignalChecked = true;
			if (m_sVolumeSignal.IsEmpty() || m_Sound.GetSignalIndex(m_sVolumeSignal) < 0)
				m_iVolumeSignal = -1;
			if (m_iVolumeSignal < 0)
				Print("[Physics Moorings] Anchor audio needs a SignalsManagerComponent and connected volume signal: " + m_sVolumeSignal, LogLevel.WARNING);
		}
		// Do not play an unattenuated custom event if its gain input is missing.
		if (m_iVolumeSignal < 0)
			return;
		vector transform[4];
		owner.GetWorldTransform(transform);
		transform[3] = owner.CoordToParent(m_vSoundOffset);
		float range = Math.Clamp(m_fSoundRange, 0, 1000);
		float distance = AudioSystem.GetDistance(transform[3]);
		float volume = 0;
		if (distance >= 0 && distance < range)
			volume = Math.Clamp(m_fSoundVolume, 0, 1) * Math.Clamp(m_SoundFalloff.Compute(distance / range), 0, 1);
		m_SoundSignals.SetSignalValue(m_iVolumeSignal, volume);
		if (volume <= 0)
		{
			StopSound();
			return;
		}
		m_Sound.SetTransformation(transform);
		if (m_AudioHandle != AudioHandle.Invalid && !m_Sound.IsFinishedPlaying(m_AudioHandle))
		{
			m_Sound.SetSoundTransformation(m_AudioHandle, transform);
			return;
		}
		m_fSoundRetry -= timeSlice;
		if (m_fSoundRetry > 0)
			return;
		m_fSoundRetry = 0.25;
		m_AudioHandle = m_Sound.SoundEvent(eventName);
		if (m_AudioHandle != AudioHandle.Invalid)
			m_Sound.SetSoundTransformation(m_AudioHandle, transform);
	}

	protected void StopSound()
	{
		if (m_AudioHandle != AudioHandle.Invalid)
			AudioSystem.TerminateSoundFadeOut(m_AudioHandle, m_fSoundFadeOut > 0, Math.Max(0, m_fSoundFadeOut));
		m_AudioHandle = AudioHandle.Invalid;
	}

	override void OnDelete(IEntity owner)
	{
		StopSound();
		DeleteCable();
		ClearModel();
		super.OnDelete(owner);
	}
}
