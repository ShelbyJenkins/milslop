enum MP_EVehiclePilotState
{
	IDLE,
	BOARDING,
	READY,
	STOPPED
}

void MP_VehiclePilotReadyMethod(MP_VehiclePilotComponent pilot);
typedef func MP_VehiclePilotReadyMethod;
typedef ScriptInvokerBase<MP_VehiclePilotReadyMethod> MP_VehiclePilotReadyInvoker;
void MP_VehiclePilotStoppedMethod(MP_VehiclePilotComponent pilot, string reason);
typedef func MP_VehiclePilotStoppedMethod;
typedef ScriptInvokerBase<MP_VehiclePilotStoppedMethod> MP_VehiclePilotStoppedInvoker;

[ComponentEditorProps(category: "GameScripted/MotorPool/Automation", description: "Boards and monitors an AI pilot. Consumers start their driving or flight behavior when ready and choose recovery after a stop. Human takeover ends automation.")]
class MP_VehiclePilotComponentClass : ScriptComponentClass {}

class MP_VehiclePilotComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Spawn a pilot one second after this vehicle is created. Otherwise the consumer calls Start with existing crew or asks it to spawn crew.")]
	protected bool m_bStartOnSpawn;
	[Attribute("0", UIWidgets.CheckBox, "Allow a vehicle's player interaction to replace an internally spawned AI pilot. Borrowed crew and player-controlled actors are never removed.")]
	protected bool m_bAllowPlayerTakeover;
	[Attribute("{DCB41B3746FDD1BE}Prefabs/Characters/Factions/OPFOR/USSR_Army/Character_USSR_Rifleman.et", UIWidgets.ResourceNamePicker, "Pilot to create when Start is called without a driver. Existing crew are never replaced.", "et")]
	protected ResourceName m_rPilotPrefab;
	[Attribute("10", UIWidgets.EditBox, "Seconds allowed for boarding, retrying every quarter second.", "0.25 60 0.25")]
	protected float m_fBoardingTimeout;
	[Attribute("0", UIWidgets.EditBox, "Seconds without reported progress before stopping. Zero disables this check. The consumer reports increasing route progress and resets it when changing routes.", "0 600 1")]
	protected float m_fProgressTimeout;
	[Attribute("3", UIWidgets.EditBox, "Increase in reported progress that resets the timeout. Use metres for distance along a route.", "0 100 0.1")]
	protected float m_fMinimumProgress;

	protected IEntity m_Driver;
	protected SCR_AIGroup m_Group;
	protected BaseCompartmentSlot m_PilotSeat;
	protected MP_EVehiclePilotState m_eState;
	protected bool m_bOwnsCrew;
	protected bool m_bHadGroup;
	protected bool m_bSeatRequired = true;
	protected float m_fBoardingStarted;
	protected float m_fLastProgressTime;
	protected float m_fLastProgress;
	protected string m_sStopReason;
	protected ref MP_VehiclePilotReadyInvoker m_OnReady = new MP_VehiclePilotReadyInvoker();
	protected ref MP_VehiclePilotStoppedInvoker m_OnStopped = new MP_VehiclePilotStoppedInvoker();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient()) return;
		if (m_bStartOnSpawn) GetGame().GetCallqueue().CallLater(Start, 1000, false, null, null);
	}

	IEntity GetDriver() { return m_Driver; }
	SCR_AIGroup GetGroup() { return m_Group; }
	bool IsReady() { return m_eState == MP_EVehiclePilotState.READY; }
	bool IsStopped() { return m_eState == MP_EVehiclePilotState.STOPPED; }
	string GetStopReason() { return m_sStopReason; }
	MP_VehiclePilotReadyInvoker GetOnReady() { return m_OnReady; }
	MP_VehiclePilotStoppedInvoker GetOnStopped() { return m_OnStopped; }

	bool CanHandOverToPlayer()
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetOwner());
		return m_bAllowPlayerTakeover && m_bOwnsCrew && IsReady() && seat && MP_VehicleCrew.IsConscious(seat.GetOccupant())
			&& !MP_VehicleCrew.IsPlayer(seat.GetOccupant());
	}

	// The vehicle interaction validates the player and preserves any desired controls.
	bool HandOverToPlayer()
	{
		if (Replication.IsClient() || !CanHandOverToPlayer()
			|| !MP_VehicleCrew.IsPilotSeated(GetOwner(), m_Driver)) return false;
		Stop("human_takeover");
		ReleaseCrew();
		return true;
	}

	bool Start(IEntity driver = null, SCR_AIGroup group = null)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient() || m_eState == MP_EVehiclePilotState.BOARDING || IsReady()) return false;
		GetGame().GetCallqueue().Remove(Start);
		if (!driver || driver != m_Driver || group != m_Group) ReleaseCrew();
		m_Driver = driver;
		m_Group = group;
		m_bSeatRequired = true;
		m_sStopReason = string.Empty;
		m_eState = MP_EVehiclePilotState.BOARDING;
		m_PilotSeat = MP_VehicleCrew.PilotSeat(GetOwner());
		if (!MP_VehicleCrew.IsAlive(GetOwner()) || !m_PilotSeat)
		{
			Stop("vehicle_unavailable");
			return false;
		}
		IEntity occupant = m_PilotSeat.GetOccupant();
		if (MP_VehicleCrew.IsPlayer(driver) || MP_VehicleCrew.IsPlayer(occupant))
		{
			Stop("human_takeover");
			return false;
		}
		if (occupant && occupant != driver)
		{
			Stop("pilot_seat_occupied");
			return false;
		}
		if (!driver)
		{
			AIGroup spawnedGroup;
			m_bOwnsCrew = true;
			m_Driver = m_PilotSeat.SpawnCharacterInCompartment(m_rPilotPrefab, spawnedGroup);
			m_Group = SCR_AIGroup.Cast(spawnedGroup);
			if (!m_Driver || !m_Group)
			{
				Stop("pilot_spawn");
				return false;
			}
			m_Group.SetDeleteWhenEmpty(false);
		}
		m_bHadGroup = m_Group != null;
		// Unseated crew need native boarding even far from players; seated scripted pilots stay paused.
		AIControlComponent control = AIControlComponent.Cast(m_Driver.FindComponent(AIControlComponent));
		if (control && control.GetControlAIAgent() && !MP_VehicleCrew.IsPilotSeated(GetOwner(), m_Driver))
			control.GetControlAIAgent().SetPermanentLOD(0);
		m_fBoardingStarted = Now();
		GetGame().GetCallqueue().CallLater(UpdatePilot, 250, true);
		UpdatePilot();
		return !IsStopped();
	}

	protected float Now() { return GetOwner().GetWorld().GetWorldTime() / 1000.0; }

	// Call before an intentional exit. Health and human-takeover checks continue.
	void SetSeatRequired(bool required) { m_bSeatRequired = required; }

	void ResetProgress(float progress = 0, float delaySeconds = 0)
	{
		m_fLastProgress = progress;
		m_fLastProgressTime = Now() + Math.Max(delaySeconds, 0);
	}

	void ReportProgress(float progress)
	{
		if (IsReady() && progress > m_fLastProgress + m_fMinimumProgress) ResetProgress(progress);
	}

	protected void UpdatePilot()
	{
		if (m_eState != MP_EVehiclePilotState.BOARDING && !IsReady()) return;
		if (MP_VehicleCrew.IsPlayer(m_Driver) || (m_PilotSeat && MP_VehicleCrew.IsPlayer(m_PilotSeat.GetOccupant())))
		{
			Stop("human_takeover");
			return;
		}
		if (!MP_VehicleCrew.IsAlive(GetOwner()) || !MP_VehicleCrew.IsConscious(m_Driver))
		{
			Stop("pilot_or_vehicle_unavailable");
			return;
		}
		if (m_bHadGroup && !m_Group)
		{
			Stop("pilot_group_missing");
			return;
		}
		bool seated = MP_VehicleCrew.IsPilotSeated(GetOwner(), m_Driver);
		if (m_eState == MP_EVehiclePilotState.BOARDING)
		{
			if (!seated)
			{
				SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Driver.FindComponent(SCR_CompartmentAccessComponent));
				if (!access || Now() >= m_fBoardingStarted + m_fBoardingTimeout) Stop("seating_timeout");
				else if (!access.IsGettingIn()) access.GetInVehicle(GetOwner(), m_PilotSeat, true, -1, ECloseDoorAfterActions.INVALID, false);
				return;
			}
			m_eState = MP_EVehiclePilotState.READY;
			ResetProgress();
			OnPilotReady();
			if (IsReady()) m_OnReady.Invoke(this);
		}
		else if (m_bSeatRequired && !seated)
		{
			Stop("pilot_unseated");
			return;
		}
		if (!IsReady()) return;
		UpdateAutomation();
		if (IsReady() && m_fProgressTimeout > 0 && Now() > m_fLastProgressTime + m_fProgressTimeout) Stop("no_progress");
	}

	protected void OnPilotReady() {}
	protected void UpdateAutomation() {}
	protected void OnPilotStopped(string reason) {}

	void Stop(string reason = "stopped")
	{
		GetGame().GetCallqueue().Remove(Start);
		GetGame().GetCallqueue().Remove(UpdatePilot);
		if (IsStopped()) return;
		m_eState = MP_EVehiclePilotState.STOPPED;
		m_sStopReason = reason;
		MP_VehicleAI.PauseDriver(m_Driver, m_Group);
		OnPilotStopped(reason);
		m_OnStopped.Invoke(this, reason);
	}

	// Stops do not delete actors. The caller decides when to release internally
	// spawned crew; actors supplied to Start always remain the caller's property.
	void ReleaseCrew()
	{
		if (m_bOwnsCrew) MP_VehicleCrew.DeleteOwnedCrew(m_Driver, m_Group);
		m_bOwnsCrew = false;
		m_Driver = null;
		m_Group = null;
	}

	void CopyConfigurationTo(MP_VehiclePilotComponent next)
	{
		next.m_bStartOnSpawn = m_bStartOnSpawn;
		next.m_bAllowPlayerTakeover = m_bAllowPlayerTakeover;
		next.m_rPilotPrefab = m_rPilotPrefab;
		next.m_fBoardingTimeout = m_fBoardingTimeout;
		next.m_fProgressTimeout = m_fProgressTimeout;
		next.m_fMinimumProgress = m_fMinimumProgress;
	}

	override void OnDelete(IEntity owner)
	{
		Stop("deleted");
		ReleaseCrew();
		super.OnDelete(owner);
	}
}
