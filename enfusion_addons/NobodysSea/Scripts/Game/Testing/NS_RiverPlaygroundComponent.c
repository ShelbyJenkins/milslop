[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Observes free river play or runs the configured river motion check")]
class NS_RiverPlaygroundComponentClass : ScriptComponentClass {}

class NS_RiverPlaygroundComponent : ScriptComponent
{
	protected NS_RiverCurrentComponent m_Current;
	protected IEntity m_Floater;
	protected bool m_bReady;
	protected bool m_bFinished;
	protected float m_fObserveAt;
	protected float m_fPlayerReadyAt = -1;
	protected vector m_FloaterStart;
	protected int m_iImpulsesAtStart;
	protected int m_iPlayerWaterState = -1;
	protected bool m_bHintShown;
	protected bool m_bPlacedSwimmer;
	protected bool m_bSawSwimming;
	protected int m_iSwimmerUpdatesAtStart;
	protected bool m_bMotionCheck;
	protected ChimeraCharacter m_ObservedCharacter;
	protected ref array<string> m_MotionRows = {};
	protected bool m_bMotionCurrentOn;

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
		NS_TestSettings settings = NS_TestSettings.Get();
		m_bMotionCheck = settings.IsAutomated() && settings.m_eSuite == NS_ETestSuite.RiverMotion;
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished)
			return;
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_bMotionCheck && m_fPlayerReadyAt >= 0 && m_ObservedCharacter && m_Current && m_Floater)
			RecordMotion(now);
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
			vector probe = m_Floater.GetOrigin();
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
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		if (!Replication.IsClient())
			player = NS_TrialUtils.FirstPlayer();
		ChimeraCharacter character = ChimeraCharacter.Cast(player);
		if (!character)
			return;
		m_ObservedCharacter = character;
		ObserveCharacter(character);
		if (!m_bHintShown && SCR_PlayerController.GetLocalControlledEntity() == player)
		{
			m_bHintShown = true;
			SCR_HintManagerComponent.ShowHint(SCR_HintUIInfo.CreateInfo("Steady river current. Follow the beach balls into the creek. Respawn returns to the bank. Character current starts while swimming; grounded wading uses native movement.", "River playground", 15, EHint.UNDEFINED, EFieldManualEntryId.NONE, false));
		}
		if (!m_bMotionCheck)
			return;
		if (m_fPlayerReadyAt < 0)
		{
			m_fPlayerReadyAt = now;
			m_FloaterStart = m_Floater.GetOrigin();
			m_iImpulsesAtStart = m_Current.GetAppliedImpulseCount();
			m_iSwimmerUpdatesAtStart = m_Current.GetAppliedSwimmerUpdateCount();
			if (!Replication.IsClient())
				m_Current.SetRiverSpeed(0);
			Print(string.Format("NS_NET event=playground_player_ready client=%1 position=%2 sphere=%3 speed=%4", Replication.IsClient(), player.GetOrigin(), m_FloaterStart, m_Current.GetRiverSpeed()), LogLevel.DEBUG);
			return;
		}
		if (!m_bPlacedSwimmer && now - m_fPlayerReadyAt >= 2 && SCR_PlayerController.GetLocalControlledEntity() == player)
		{
			m_bPlacedSwimmer = true;
			character.GetCharacterController().SetInThirdPersonView(true);
			player.SetOrigin(Vector(9382, 42.6, 1900));
			if (player.GetPhysics())
				player.GetPhysics().SetVelocity(vector.Zero);
			Print(string.Format("NS_NET event=playground_swim_entry client=%1 position=%2", Replication.IsClient(), player.GetOrigin()), LogLevel.DEBUG);
		}
		if (!m_bMotionCurrentOn && !Replication.IsClient() && now - m_fPlayerReadyAt >= 8)
		{
			m_bMotionCurrentOn = true;
			m_Current.SetRiverSpeed(0.8);
		}
		if (now - m_fPlayerReadyAt < 24)
			return;
		WriteMotion();
		float dx = m_Floater.GetOrigin()[0] - m_FloaterStart[0];
		int impulses = m_Current.GetAppliedImpulseCount() - m_iImpulsesAtStart;
		int swimmerUpdates = m_Current.GetAppliedSwimmerUpdateCount() - m_iSwimmerUpdatesAtStart;
		bool valid = dx > 0.3 && m_bSawSwimming && Math.AbsFloat(m_Current.GetRiverSpeed() - 0.8) < 0.001 && m_Current.IsFlowReversed();
		if (Replication.IsClient())
			valid = valid && impulses == 0 && swimmerUpdates > 10;
		else
			valid = valid && impulses > 10 && swimmerUpdates == 0;
		Print(string.Format("NS_NET event=playground_observed client=%1 sphere_dx=%2 impulses=%3 current=%4 swimming=%5 swimmer_updates=%6 valid=%7", Replication.IsClient(), dx, impulses, m_Current.GetRiverSpeed(), m_bSawSwimming, swimmerUpdates, valid), LogLevel.NORMAL);
		if (!valid)
			Print("NS_NET event=error reason=playground_motion_or_settings_failed", LogLevel.ERROR);
		else if (Replication.IsClient())
			Print("NS_NET_CLIENT event=complete playground=1", LogLevel.NORMAL);
		else
			Print("NS_NET event=complete playground=1", LogLevel.NORMAL);
		m_bFinished = true;
	}

	protected void RecordMotion(float now)
	{
		Physics playerBody = m_ObservedCharacter.GetPhysics();
		Physics sphereBody = m_Floater.GetPhysics();
		if (!playerBody || !sphereBody)
			return;
		vector p = m_ObservedCharacter.GetOrigin();
		vector v = playerBody.GetVelocity();
		vector b = m_Floater.GetOrigin();
		vector bv = sphereBody.GetVelocity();
		bool swimming = m_ObservedCharacter.GetCharacterController().IsSwimming();
		string row = string.Format("%1,%2,%3,%4,%5,%6,%7,%8", (now - m_fPlayerReadyAt).ToString(-1, 6), p[0].ToString(-1, 6), p[1].ToString(-1, 6), p[2].ToString(-1, 6), v[0].ToString(-1, 6), v[1].ToString(-1, 6), v[2].ToString(-1, 6), swimming);
		row += string.Format(",%1,%2,%3,%4,%5,%6,%7,%8,%9", m_Current.GetRiverSpeed(), m_Current.GetAppliedSwimmerUpdateCount(), m_Current.GetAppliedImpulseCount(), b[0].ToString(-1, 6), b[1].ToString(-1, 6), b[2].ToString(-1, 6), bv[0].ToString(-1, 6), bv[1].ToString(-1, 6), bv[2].ToString(-1, 6));
		vector phys[4];
		m_ObservedCharacter.GetAnimationComponent().PhysicsGetTransformWS(phys);
		vector eye = m_ObservedCharacter.EyePosition();
		vector movement = m_ObservedCharacter.GetCharacterController().GetMovementInput();
		row += string.Format(",%1,%2,%3,%4,%5,%6,%7", phys[3][0].ToString(-1, 6), phys[3][1].ToString(-1, 6), phys[3][2].ToString(-1, 6), eye[0].ToString(-1, 6), eye[1].ToString(-1, 6), eye[2].ToString(-1, 6), movement.Length());
		m_MotionRows.Insert(row);
	}

	protected void WriteMotion()
	{
		FileHandle csv = FileIO.OpenFile("$profile:river-motion.csv", FileMode.WRITE);
		if (!csv)
		{
			Print("NS_NET event=error reason=motion_csv_unavailable", LogLevel.ERROR);
			return;
		}
		csv.WriteLine("age_s,x,y,z,vx,vy,vz,swimming,current,swimmer_updates,body_impulses,sphere_x,sphere_y,sphere_z,sphere_vx,sphere_vy,sphere_vz,physical_x,physical_y,physical_z,eye_x,eye_y,eye_z,movement_input");
		foreach (string row : m_MotionRows)
			csv.WriteLine(row);
		csv.Close();
		Print(string.Format("NS_NET event=motion_file client=%1 rows=%2 path=$profile:river-motion.csv", Replication.IsClient(), m_MotionRows.Count()), LogLevel.NORMAL);
	}

	protected void ObserveCharacter(ChimeraCharacter character)
	{
		SCR_CharacterBuoyancyComponent buoyancy = SCR_CharacterBuoyancyComponent.Cast(character.FindComponent(SCR_CharacterBuoyancyComponent));
		CharacterControllerComponent controller = character.GetCharacterController();
		if (!buoyancy || !controller)
			return;
		int state;
		if (buoyancy.IsInWater())
			state = 1;
		if (controller.IsSwimming())
		{
			state = 2;
			m_bSawSwimming = true;
		}
		if (state == m_iPlayerWaterState)
			return;
		m_iPlayerWaterState = state;
		string label = "dry";
		if (state == 1)
			label = "wading";
		else if (state == 2)
			label = "swimming";
		Print(string.Format("NS_RIVER_PLAY player_state=%1 client=%2 position=%3 character_updates=%4", label, Replication.IsClient(), character.GetOrigin(), m_Current.GetAppliedSwimmerUpdateCount()), LogLevel.DEBUG);
	}
}
