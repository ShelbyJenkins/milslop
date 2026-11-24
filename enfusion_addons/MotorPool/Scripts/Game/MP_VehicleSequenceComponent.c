[ComponentEditorProps(category: "GameScripted/MotorPool", description: "Reusable vehicle sequence. Parent it to a vehicle to start automatically, or start an execution for an explicit vehicle. Waypoint and event children author its route.")]
class MP_VehicleSequenceComponentClass : ScriptComponentClass {}

class MP_VehicleSequenceComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Start this sequence on its parent vehicle when it spawns. Disable when a caller starts each execution.")]
	protected bool m_bAutoStart;
	[Attribute("0", UIWidgets.CheckBox, "Start the engine at idle when the sequence starts. Movement rules take precedence.")]
	protected bool m_bStartEngineOnSpawn;
	[Attribute("", UIWidgets.Object, "Timed fixed or random controls. The last matching rule wins. Boat Navigation supplies its route automatically.", category: "Movement overrides")]
	protected ref array<ref MP_VehicleSequenceRule> m_aRules;
	[Attribute("", UIWidgets.Object, "Actions timed from sequence start. Timers run independently of navigation.")]
	protected ref array<ref MP_VehicleSequenceAction> m_aEvents;
	[Attribute("", UIWidgets.Object, "Actions timed from arrival and stopping at the route's endpoint. Cancellation, a cutoff and player takeover do not trigger these.")]
	protected ref array<ref MP_VehicleSequenceAction> m_aArrivalEvents;

	protected ref MP_VehicleSequence m_Automatic;
	protected float m_fSpawnTime;
	protected bool m_bAttemptedStart;

	MP_VehicleSequence Start(IEntity vehicle, MP_PathRule routeOverride = null)
	{
		MP_VehicleSequence run = new MP_VehicleSequence();
		if (!run.Initialize(this, vehicle, routeOverride)) return null;
		return run;
	}

	MP_VehicleNavigationDriver CreateNavigation(IEntity vehicle)
	{
		MP_VehicleNavigationComponent component = MP_VehicleNavigationComponent.FindNavigation(vehicle);
		if (component) return component.GetDriver();
		return null;
	}

	MP_VehicleNavigationDriver GetNavigation()
	{
		if (m_Automatic) return m_Automatic.GetNavigation();
		return null;
	}

	static MP_VehicleNavigationDriver FindNavigation(IEntity vehicle)
	{
		if (!vehicle) return null;
		MP_VehicleNavigationDriver running = MP_VehicleSequence.FindNavigation(vehicle);
		if (running) return running;
		MP_VehicleSequenceComponent sequence = MP_VehicleSequenceComponent.Cast(vehicle.FindComponent(MP_VehicleSequenceComponent));
		if (sequence && sequence.GetNavigation()) return sequence.GetNavigation();
		for (IEntity child = vehicle.GetChildren(); child; child = child.GetSibling())
		{
			sequence = MP_VehicleSequenceComponent.Cast(child.FindComponent(MP_VehicleSequenceComponent));
			if (sequence && sequence.GetNavigation()) return sequence.GetNavigation();
		}
		MP_VehicleNavigationComponent component = MP_VehicleNavigationComponent.FindNavigation(vehicle);
		if (component) return component.GetDriver();
		return null;
	}

	static IEntity FindVehicle(IEntity owner)
	{
		while (owner)
		{
			if (owner.FindComponent(BaseVehicleControllerComponent)) return owner;
			owner = owner.GetParent();
		}
		return null;
	}

	MP_VehicleSequence GetExecution() { return m_Automatic; }
	bool OwnsNavigation() { return false; }
	bool ValidateVehicle(Resource vehicle, bool wheeledDrive, bool hasNavigation, out string reason)
	{
		if (!m_aRules || m_aRules.IsEmpty() || (wheeledDrive && hasNavigation)) return true;
		reason = "sequence movement needs MotorPool navigation, a car controller and wheeled simulation";
		return false;
	}
	bool StartsEngine() { return m_bStartEngineOnSpawn; }
	bool RestartsEngine() { return true; }

	void BuildRules(notnull array<ref MP_VehicleSequenceRule> rules, IEntity vehicle)
	{
		if (m_aRules)
			foreach (MP_VehicleSequenceRule rule : m_aRules)
				if (rule) rules.Insert(MP_VehicleSequenceRule.Cast(CopyAuthored(rule)));
		PrepareRules(rules, vehicle);
	}

	void BuildActions(notnull array<ref MP_VehicleSequenceAction> actions)
	{
		if (m_aEvents)
			foreach (MP_VehicleSequenceAction authored : m_aEvents)
				if (authored) actions.Insert(MP_VehicleSequenceAction.Cast(CopyAuthored(authored)));
		if (m_aArrivalEvents)
		{
			foreach (MP_VehicleSequenceAction arrival : m_aArrivalEvents)
			{
				if (!arrival) continue;
				MP_VehicleSequenceAction action = MP_VehicleSequenceAction.Cast(CopyAuthored(arrival));
				if (!action) continue;
				action.m_bOnArrival = true;
				actions.Insert(action);
			}
		}
		CollectActions(actions);
	}

	static Managed CopyAuthored(Managed value)
	{
		Resource resource = BaseContainerTools.CreateContainerFromInstance(value);
		if (!resource || !resource.IsValid()) return null;
		return BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer());
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient()) return;
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME);
	}

	override void EOnInit(IEntity owner)
	{
		m_fSpawnTime = owner.GetWorld().GetWorldTime();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!IsActive() || !m_bAutoStart) return;
		if (!m_bAttemptedStart)
		{
			IEntity vehicle = FindVehicle(owner);
			if (!vehicle && owner.GetWorld().GetWorldTime() - m_fSpawnTime < 5000) return;
			m_bAttemptedStart = true;
			m_Automatic = Start(vehicle);
			if (!m_Automatic) Print("MotorPool sequence: could not start on parent vehicle", LogLevel.ERROR);
		}
		if (m_Automatic) m_Automatic.Update(timeSlice);
	}

	override void EOnDeactivate(IEntity owner)
	{
		if (m_Automatic) m_Automatic.Cancel();
		super.EOnDeactivate(owner);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Automatic) m_Automatic.Cancel();
		super.OnDelete(owner);
	}

	protected void PrepareRules(notnull array<ref MP_VehicleSequenceRule> rules, IEntity vehicle) {}
	protected void CollectActions(notnull array<ref MP_VehicleSequenceAction> actions) {}

	float GetRouteTurnRadius(float speedKmh, IEntity vehicle = null) { return 0; }
	bool IsRouteLooped() { return false; }
	float GetRouteSpeed(IEntity vehicle = null) { return 20; }
	float GetRouteTopSpeed() { return GetRouteSpeed(); }
	float GetRouteThrottle() { return 1; }
	float GetRouteSpeedForThrottle(float throttle, IEntity vehicle = null) { return GetRouteTopSpeed() * throttle; }

#ifdef WORKBENCH
	void BeginRoutePreview() {}
	void EndRoutePreview() {}
	//! Thrust at this throttle (m/s2), quadratic drag (1/m), linear drag (1/s); zero keeps constant-speed timing.
	vector GetRoutePreviewDynamics(float throttle) { return vector.Zero; }
	bool AdvanceRoutePreview(MP_VehiclePath path, MP_VehicleRouteState state, float seconds) { return false; }
	MP_VehicleRouteState CreateRoutePreviewState() { return new MP_VehicleRouteState(); }
	void AddRoutePreviewInputs(array<vector> inputs) {}
	string GetRoutePreviewProblem() { return string.Empty; }
	float GetRoutePreviewTurnRadius(float speedKmh, float throttle = 1) { return GetRouteTurnRadius(speedKmh); }
	bool CanRoutePreviewPivot(float speedKmh, float headingError) { return false; }
	bool GetRoutePreviewStopsAtEnd() { return true; }
	float GetRoutePreviewLookAhead(float speedKmh, float throttle) { return Math.Max(1, GetRouteTurnRadius(speedKmh)); }
	bool IsRoutePreviewEnabled() { return true; }
	bool GetRoutePreviewTiming(out float departure, out float cutoff, out bool rough) { return false; }
#endif
}
