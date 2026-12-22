[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Checks the river playground's water and shows its hint")]
class NS_RiverPlaygroundComponentClass : ScriptComponentClass {}

class NS_RiverPlaygroundComponent : ScriptComponent
{
	// In mid-creek, at the surface. RiverMotion puts its swimmer here.
	protected static const vector SWIM_POINT = "9374 44.25 1904.5";
	protected NS_RiverCurrentComponent m_Current;
	protected IEntity m_Floater;
	protected bool m_bReady;
	protected bool m_bFinished;
	protected float m_fObserveAt;
	protected bool m_bHintShown;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		if (!RiverEntity.Cast(owner.GetWorld().FindEntityByName("NS_PlaygroundCreek")))
		{
			Print("NS_NET event=error reason=playground_river_not_found", LogLevel.ERROR);
			return;
		}
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished)
			return;
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (now < m_fObserveAt)
			return;
		m_fObserveAt = now + 0.5;
		if (!m_Current)
			m_Current = NS_RiverCurrentComponent.Cast(owner.FindComponent(NS_RiverCurrentComponent));
		// The heavy sphere passes through the reeds that catch beach balls.
		if (!m_Floater)
			m_Floater = owner.GetWorld().FindEntityByName("NS_PlaygroundSphere");
		if (!m_Current || !m_Current.IsRiverGeometryReady() || !m_Floater)
			return;
		if (!m_bReady)
		{
			m_bReady = true;
			// The sphere is already drifting, over a bed that varies by a few centimetres.
			vector probe = SWIM_POINT;
			vector surface;
			EWaterSurfaceType waterType;
			bool waterFound = NS_CurrentComponent.QueryWaterSurface(owner.GetWorld(), probe, surface, waterType);
			float depth = surface[1] - owner.GetWorld().GetSurfaceY(probe[0], probe[2]);
			Print(string.Format("NS_NET event=playground_depth client=%1 found=%2 type=%3 depth=%4 surface=%5", Replication.IsClient(), waterFound, waterType, depth, surface), LogLevel.DEBUG);
			if (!waterFound || waterType != EWaterSurfaceType.WST_RIVER || depth < 2)
			{
				Print("NS_NET event=error reason=playground_water_not_swimming_depth", LogLevel.ERROR);
				m_bFinished = true;
				return;
			}
			vector flow;
			if (!m_Current.SampleRiverVelocity(m_Floater.GetOrigin(), flow))
			{
				Print("NS_NET event=error reason=playground_sphere_outside_selected_river", LogLevel.ERROR);
				m_bFinished = true;
				return;
			}
			// The connected-client runner waits for this readiness marker.
			Print(string.Format("NS_NET event=target_ready client=%1 playground=1 speed=%2 reverse=%3 flow=%4", Replication.IsClient(), m_Current.GetRiverSpeed(), m_Current.IsFlowReversed(), flow), LogLevel.NORMAL);
		}
		if (!m_bHintShown && ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity()))
		{
			m_bHintShown = true;
			SCR_HintManagerComponent.ShowHint(SCR_HintUIInfo.CreateInfo("Steady river current. Follow the beach balls into the creek. Respawn returns to the bank. Character current starts while swimming; grounded wading uses native movement.", "River playground", 15, EHint.UNDEFINED, EFieldManualEntryId.NONE, false));
		}
	}
}
