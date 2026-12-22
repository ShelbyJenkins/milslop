modded class NS_RiverPlaygroundComponent
{
	protected float m_fPlayerReadyAt = -1;
	protected vector m_FloaterStart;
	protected int m_iImpulsesAtStart;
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
		NS_TestSettings settings = NS_TestSettings.Get();
		m_bMotionCheck = settings.IsAutomated() && settings.m_eSuite == NS_ETestSuite.RiverMotion;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		bool observe = !m_bFinished && now >= m_fObserveAt;
		if (m_bMotionCheck && !m_bFinished && m_fPlayerReadyAt >= 0 && m_ObservedCharacter && m_Current && m_Floater)
			RecordMotion(now);
		super.EOnFrame(owner, timeSlice);
		if (!m_bMotionCheck || !observe || m_bFinished || !m_bReady || !m_Floater)
			return;
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		if (!Replication.IsClient())
			player = NS_TrialUtils.FirstPlayer();
		ChimeraCharacter character = ChimeraCharacter.Cast(player);
		if (!character)
			return;
		m_ObservedCharacter = character;
		ObserveCharacter(character);
		if (m_fPlayerReadyAt < 0)
		{
			m_fPlayerReadyAt = now;
			m_FloaterStart = m_Floater.GetOrigin();
			m_iImpulsesAtStart = m_Current.GetAppliedImpulseCount();
			m_iSwimmerUpdatesAtStart = m_Current.GetAppliedSwimmerUpdateCount();
			if (!Replication.IsClient())
				m_Current.SetRiverSpeed(0);
			return;
		}
		if (!m_bPlacedSwimmer && now - m_fPlayerReadyAt >= 2 && SCR_PlayerController.GetLocalControlledEntity() == player)
		{
			m_bPlacedSwimmer = true;
			character.GetCharacterController().SetInThirdPersonView(true);
			// As deep as a swimmer floats.
			player.SetOrigin(SWIM_POINT - Vector(0, 1.4, 0));
			if (player.GetPhysics())
				player.GetPhysics().SetVelocity(vector.Zero);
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
		if (controller.IsSwimming())
			m_bSawSwimming = true;
	}
}
