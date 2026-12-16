[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Observe one armed player in the production lift field. Normal controls and optional damage.")]
class RV_StraightWallPlayerLiftExperimentComponentClass : RV_StraightWallExperimentComponentClass {}

class RV_StraightWallPlayerLiftExperimentComponent : RV_StraightWallExperimentComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Reset the player and wall 20 seconds after a completed pass.", category: "Experiment")]
	protected bool m_bRepeat;
	[Attribute("0", UIWidgets.CheckBox, "Use open water at the authored wall instead of native terrain. Place the wall offshore; the native swimmer must settle before movement starts.", category: "Experiment")]
	protected bool m_bWaterTest;
	[Attribute("0", UIWidgets.CheckBox, "For a hosted network trial, wait for a remote connection and give it the rifleman. Leave off for local play.", category: "Experiment")]
	protected bool m_bWaitForRemotePlayer;
	[Attribute("0", UIWidgets.CheckBox, "Enable contact, collision and behind-wall damage. Leave disabled while measuring flight and testing controls.", category: "Experiment")]
	protected bool m_bDamageEnabled;
	override protected bool UsesObserverCamera() { return false; }
	protected ChimeraCharacter m_Player;
	protected BaseWeaponComponent m_InitialWeapon;
	protected ref array<IEntity> m_InitialWeapons = {};
	protected float m_fRestY;
	protected float m_fFlightTime;
	protected float m_fPeak;
	protected float m_fFinishedTime;
	protected bool m_bLaunched;
	protected bool m_bFinished;
	protected bool m_bRagdolled;
	protected bool m_bPlayerBound;
	protected int m_iBindAttempts;
	protected string m_sPhase;
	protected float m_fWaterY;

	override protected bool CreateRunway()
	{
		BaseWorld world = GetOwner().GetWorld();
		if (!m_bWaterTest)
		{
			m_InitialWallCentre[1] = world.GetSurfaceY(m_InitialWallCentre[0], m_InitialWallCentre[2]);
			return true;
		}
		m_fWaterY = world.GetOceanHeight(m_InitialWallCentre[0], m_InitialWallCentre[2]);
		m_InitialWallCentre[1] = m_fWaterY;
		return world.IsOcean() && world.GetSurfaceY(m_InitialWallCentre[0], m_InitialWallCentre[2]) < m_fWaterY - 3;
	}

	override protected void BeginCycle()
	{
		m_fClock = 0;
		m_fLastReport = 0;
		m_fWallSpeed = 0;
		m_fFocusOffset = 0;
		m_fFlightTime = 0;
		m_fPeak = 0;
		m_fRestY = m_InitialWallCentre[1];
		m_bLaunched = false;
		m_bFinished = false;
		m_bRagdolled = false;
		m_bSettled = false;
		m_bResetting = false;
		if (!Replication.IsClient()) m_Provider.SetRuntimeAvailable(true);
		m_WallCentre = m_InitialWallCentre;
		vector position = m_InitialWallCentre + m_Inward * (m_fGravityStartDistance + 2.3);
		position[1] = m_InitialWallCentre[1] + 0.05;
		if (m_bWaterTest) position[1] = m_fWaterY - 0.9;
		if (!m_Player)
		{
			m_Player = ChimeraCharacter.Cast(GetOwner().GetWorld().FindEntityByName("RV_LiftTestPlayer"));
			if (Replication.IsClient())
			{
				PlayerController localController = GetGame().GetPlayerController();
				if (localController) m_Player = ChimeraCharacter.Cast(localController.GetControlledEntity());
				if (!m_Player && m_iBindAttempts++ < 240)
				{
					GetGame().GetCallqueue().CallLater(BeginCycle, 250, false);
					return;
				}
			}
			if (!m_Player) { Reject("authored player missing"); return; }
			DamageManagerComponent damage = DamageManagerComponent.Cast(m_Player.FindComponent(DamageManagerComponent));
			if (damage && !Replication.IsClient()) damage.EnableDamageHandling(m_bDamageEnabled);
			GetGame().GetCallqueue().CallLater(BindPlayer, 250, false);
		}
		if (!Replication.IsClient())
		{
			SetPlayerPosition(position);
			m_Player.GetPhysics().SetVelocity(vector.Zero);
		}
		m_bReady = true;
		m_sPhase = "Stand still for the pass; normal movement and firing are available";
		GetGame().GetCallqueue().CallLater(TriggerWall, 3000, false);
	}

	protected void BindPlayer()
	{
		if (!m_bReady || !m_Player) return;
		PlayerController controller = GetGame().GetPlayerController();
		if (Replication.IsServer() && (System.IsConsoleApp() || m_bWaitForRemotePlayer))
		{
			int localId = -1;
			if (controller) localId = controller.GetPlayerId();
			controller = null;
			array<int> players = {};
			GetGame().GetPlayerManager().GetPlayers(players);
			foreach (int playerId : players)
				if (playerId != localId) { controller = GetGame().GetPlayerManager().GetPlayerController(playerId); break; }
			if (controller && (!controller.GetRplIdentity().IsValid() || controller.GetRplIdentity() == RplIdentity.Local())) controller = null;
			if (controller)
			{
				SCR_PlayerController.Cast(controller).SetInitialMainEntity(m_Player);
				m_bPlayerBound = controller.GetControlledEntity() == m_Player;
				if (m_bPlayerBound) { Print("RV_PLAYER_LIFT event=remote_possessed"); return; }
			}
		}
		if (!Replication.IsClient() && controller && controller.GetControlledEntity() != m_Player) controller.SetControlledEntity(m_Player);
		if (!controller || controller.GetControlledEntity() != m_Player || !controller.GetPlayerCamera())
		{
			m_iBindAttempts++;
			if (m_iBindAttempts >= 240)
			{
				if (controller) PrintFormat("RV_PLAYER_LIFT event=bind_failed controlled=%1 camera=%2 playerControlled=%3", controller.GetControlledEntity(), controller.GetPlayerCamera(), m_Player.GetCharacterController().IsPlayerControlled());
				Reject("local player possession or camera unavailable");
				return;
			}
			GetGame().GetCallqueue().CallLater(BindPlayer, 250, false);
			return;
		}
		GetGame().GetCameraManager().SetCamera(controller.GetPlayerCamera());
		controller.SetCharacterCameraRenderActive(true);
		m_bPlayerBound = true;
		PrintFormat("RV_PLAYER_LIFT event=possessed playerControlled=%1 playerCamera=%2", m_Player.GetCharacterController().IsPlayerControlled(), GetGame().GetCameraManager().CurrentCamera() == controller.GetPlayerCamera());
	}

	protected void SetPlayerPosition(vector position)
	{
		vector pose[4], parent[4];
		m_Player.GetWorldTransform(pose);
		pose[3] = position;
		m_Player.GetAnimationComponent().PhysicsGetParentTransform(parent);
		m_Player.SetOrigin(position.InvMultiply4(parent));
		m_Player.SetWorldTransform(pose);
		m_Player.Update();
	}

	override protected void TriggerWall()
	{
		if (!m_Player || !m_bReady) return;
		if (!m_bPlayerBound) { GetGame().GetCallqueue().CallLater(TriggerWall, 250, false); return; }
		m_fRestY = m_Player.GetOrigin()[1];
		if (m_bWaterTest)
		{
			m_fWaterY = GetOwner().GetWorld().GetOceanHeight(m_Player.GetOrigin()[0], m_Player.GetOrigin()[2]);
			if (!m_Player.GetCharacterController().IsSwimming()) { Reject("water fixture did not settle into native swimming"); return; }
			PrintFormat("RV_PLAYER_LIFT event=swimming restY=%1 waterY=%2", m_fRestY, m_fWaterY);
		}
		m_InitialWeapon = m_Player.GetCharacterController().GetWeaponManagerComponent().GetCurrentWeapon();
		m_InitialWeapons.Clear();
		m_Player.GetCharacterController().GetWeaponManagerComponent().GetWeaponsList(m_InitialWeapons);
		m_bSettled = true;
		PrintFormat("RV_PLAYER_LIFT event=settled restY=%1 weapon=%2", m_fRestY, m_InitialWeapon);
		if (!Replication.IsClient() && !m_Motion.TriggerStraightWallMovement()) Reject("motion trigger failed");
	}

	protected void ObservePlayer(float dt)
	{
		if (!m_bReady || m_bResetting || !m_bSettled || m_bFinished || dt <= 0) return;
		vector position = m_Player.GetOrigin();
		vector centre;
		float extent = RV_WallLift.Extent(m_Player, m_Inward, centre);
		float gap = vector.Dot(centre - m_WallCentre, m_Inward) - extent;
		float height = position[1] - m_fRestY;
		m_fPeak = Math.Max(m_fPeak, height);
		CharacterAnimationComponent animation = m_Player.GetAnimationComponent();
		if (animation.IsRagdollActive()) { m_bRagdolled = true; Finish("Ragdoll observed; test failed"); return; }
		if (gap < -2) { Finish("Passed behind the wall; inspect log"); return; }
		ObserveProductionPlayer(gap, height, m_Player.GetPhysics().GetVelocity(), dt);
	}

	protected void ObserveProductionPlayer(float gap, float height, vector velocity, float dt)
	{
		float contactDistance = m_FieldSettings.GetContactDistance(m_Provider.GetZoneShape());
		// A fast launch can clear the contact band before the next drawn frame.
		float departure = vector.Dot(velocity, m_Inward) - m_fWallSpeed;
		float travel = departure * Math.Max(dt, PhysicsWorld.GetTimeSlice(m_Player));
		if (!m_bLaunched && departure > 0 && gap - travel < contactDistance + 1)
		{
			m_bLaunched = true;
			m_sPhase = "Shove / free flight";
			PrintFormat("RV_PLAYER_LIFT event=impact production=1 gap=%1 height=%2 velocity=%3", gap, height, velocity);
			if (m_bWaterTest) Report("impact_state");
		}
		if (!m_bLaunched) return;
		m_fFlightTime += dt;
		bool landed = !m_Player.GetAnimationComponent().PhysicsIsFalling() && height < 0.15;
		if (m_bWaterTest) landed = m_Player.GetCharacterController().IsSwimming() && velocity[1] <= 0;
		if (m_fFlightTime > 0.2 && landed)
		{
			PrintFormat("RV_PLAYER_LIFT event=landing production=1 gap=%1 beyondLiftoff=%2 flight=%3 peak=%4", gap, gap - m_fLiftoffDistance, m_fFlightTime, m_fPeak);
			Finish("Production landing - native controls available");
		}
	}

	protected void Finish(string phase)
	{
		m_bFinished = true;
		m_fFinishedTime = m_fClock;
		m_sPhase = phase;
		Report("finished");
	}

	protected void Report(string eventName)
	{
		Physics physics = m_Player.GetPhysics();
		if (!physics) return;
		CharacterControllerComponent controller = m_Player.GetCharacterController();
		BaseWeaponComponent weapon = controller.GetWeaponManagerComponent().GetCurrentWeapon();
		PrintFormat("RV_PLAYER_LIFT event=%1 phase=%2 position=%3 velocity=%4 height=%5 falling=%6 ragdoll=%7 sameWeapon=%8", eventName, m_sPhase, m_Player.GetOrigin(), physics.GetVelocity(), m_Player.GetOrigin()[1] - m_fRestY, controller.IsFalling(), m_bRagdolled, weapon && weapon == m_InitialWeapon);
		int ammo = -1;
		array<IEntity> heldWeapons = {};
		controller.GetWeaponManagerComponent().GetWeaponsList(heldWeapons);
		int retained;
		foreach (IEntity original : m_InitialWeapons)
			if (original && heldWeapons.Contains(original)) retained++;
		PrintFormat("RV_PLAYER_LIFT event=inventory original=%1 retained=%2", m_InitialWeapons.Count(), retained);
		if (weapon && weapon.GetCurrentMuzzle()) ammo = weapon.GetCurrentMuzzle().GetAmmoCount();
		PrintFormat("RV_PLAYER_LIFT event=controls moveDisabled=%1 weaponDisabled=%2 canFire=%3 ammo=%4 moveInput=%5", controller.GetDisableMovementControls(), controller.GetDisableWeaponControls(), controller.CanFire(), ammo, controller.GetMovementInput());
		RplComponent replication = RplComponent.Cast(m_Player.FindComponent(RplComponent));
		if (replication) PrintFormat("RV_PLAYER_LIFT event=ownership proxy=%1 owner=%2 playerControlled=%3", replication.IsProxy(), replication.IsOwner(), controller.IsPlayerControlled());
		if (m_bWaterTest)
		{
			vector bottom = RV_WallLift.Bottom(m_Player, 0);
			float water;
			RV_WallLift.WaterSurface(GetOwner().GetWorld(), bottom, water);
			BuoyancyComponent buoyancy = m_Player.GetAnimationComponent().GetKinematicBuoyancyComponent();
			PrintFormat("RV_PLAYER_LIFT event=water swimming=%1 boundsClearance=%2 inWater=%3", controller.IsSwimming(), bottom[1] - water, buoyancy && buoyancy.IsInWater());
		}
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!UpdateWallFrame(timeSlice) || !m_Player) return;
		ObservePlayer(timeSlice);
		m_Markers.Clear();
		DrawMarker(m_FieldSettings.GetContactDistance(m_Provider.GetZoneShape()), 0xFFFF4444, 4);
		DrawMarker(m_fLiftoffDistance, 0xFFFFFF33, 0);
		DrawMarker(m_fGravityStartDistance, 0xFF33CCFF, 0);
		CharacterControllerComponent controller = m_Player.GetCharacterController();
		bool equipped = controller.GetWeaponManagerComponent().GetCurrentWeapon() != null;
		string resetHint;
		if (m_bFinished && m_bRepeat) resetHint = string.Format(" | reset in %1 s", Math.Max(0, Math.Ceil(20 - (m_fClock - m_fFinishedTime))));
		m_Label.SetText(string.Format("Armed player lift | wall %1 m/s | damage enabled %7\n%2%3\nHeight %4 m | weapon equipped %5 | ragdoll %6 | controls: native", Math.Round(m_fWallSpeed * 100) / 100, m_sPhase, resetHint, Math.Round((m_Player.GetOrigin()[1] - m_fRestY) * 100) / 100, equipped, m_bRagdolled, m_bDamageEnabled));
		if (m_fClock - m_fLastReport >= 1)
		{
			m_fLastReport = m_fClock;
			Report("sample");
		}
		if (!Replication.IsClient() && m_bRepeat && m_bFinished && m_fClock - m_fFinishedTime >= 20)
		{
			m_bResetting = true;
			m_Provider.SetRuntimeAvailable(false);
			GetGame().GetCallqueue().CallLater(BeginCycle, 1000, false);
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(BindPlayer);
		super.OnDelete(owner);
	}
}
