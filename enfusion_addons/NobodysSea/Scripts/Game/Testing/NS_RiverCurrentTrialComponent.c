[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Selected river references, authored current, and synchronized connected-client motion")]
class NS_RiverCurrentTrialComponentClass : NS_CurrentNetworkTrialComponentClass {}

class NS_RiverCurrentTrialComponent : NS_CurrentNetworkTrialComponent
{
	protected NS_RiverCurrentComponent m_River;
	protected NS_RiverCurrentComponent m_SecondRiver;
	protected NS_RiverCurrentComponent m_MissingRiver;
	protected NS_CurrentComponent m_Ocean;
	protected RiverEntity m_UnselectedRiver;
	protected vector m_UnselectedSite;
	protected bool m_bGeometryChecked;
	protected int m_iExclusionSite = -1;
	protected float m_fExclusionStart;
	protected int m_iExclusionImpulses;
	protected int m_iExclusionWetSamples;
	protected int m_iOceanBeforeMain;
	protected bool m_bPreflightDone;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		// Everon's generated RiverEntity children are unnamed, so name two known
		// ones before physics begins, as an authored world would.
		RiverEntity second = NS_EveronRiverTestUtils.BindRiver(owner.GetWorld(), "NS_TrialSecondRiver", Vector(9873.51, 6.42, 265.563));
		m_UnselectedRiver = NS_EveronRiverTestUtils.BindRiver(owner.GetWorld(), "NS_TrialUnselectedRiver", Vector(4856.71, 53.14, 5604.23));
		if (!second || !m_UnselectedRiver)
			Fail("fixture_could_not_name_native_rivers");
	}

	override protected bool InitializeControllers(IEntity owner)
	{
		m_River = NS_RiverCurrentComponent.Cast(owner.FindComponent(NS_RiverCurrentComponent));
		m_Current = m_River;
		IEntity second = owner.GetWorld().FindEntityByName("NS_RiverTrialSecondController");
		IEntity missing = owner.GetWorld().FindEntityByName("NS_RiverTrialMissingController");
		IEntity ocean = owner.GetWorld().FindEntityByName("NS_RiverTrialOceanController");
		if (second)
			m_SecondRiver = NS_RiverCurrentComponent.Cast(second.FindComponent(NS_RiverCurrentComponent));
		if (missing)
			m_MissingRiver = NS_RiverCurrentComponent.Cast(missing.FindComponent(NS_RiverCurrentComponent));
		if (ocean)
			m_Ocean = NS_CurrentComponent.Cast(ocean.FindComponent(NS_CurrentComponent));
		return m_River && m_SecondRiver && m_MissingRiver && m_Ocean;
	}

	override protected bool SetTrialCurrent(bool enabled)
	{
		float speed;
		if (enabled)
		{
			speed = 0.8;
			if (m_iNetworkPhase == 2)
				m_River.SetReverseFlow(false);
		}
		return m_River.SetRiverSpeed(speed);
	}

	override protected float TrialCurrentSpeed() { return m_River.GetRiverSpeed(); }

	protected bool GeometryReady()
	{
		return m_River.IsRiverGeometryReady() && m_SecondRiver.IsRiverGeometryReady() && m_MissingRiver.IsRiverGeometryReady();
	}

	override protected void DriveServer(IEntity owner)
	{
		if (!GeometryReady())
			return;
		if (!m_bPreflightDone)
		{
			RunPreflight(owner);
			return;
		}
		super.DriveServer(owner);
		if (m_Ocean.GetAppliedImpulseCount() != m_iOceanBeforeMain)
			Fail("ocean_current_reached_river_floater");
		if (m_SecondRiver.GetAppliedImpulseCount() != 0 || m_MissingRiver.GetAppliedImpulseCount() != 0)
			Fail("unrelated_reference_applied_impulse");
	}

	override protected void ObserveClient(IEntity owner)
	{
		if (!GeometryReady())
			return;
		if (!m_bGeometryChecked && m_River.GetRiverSpeed() > 0.7 && m_River.IsFlowReversed())
		{
			m_bGeometryChecked = true;
			if (!CheckSelectedGeometry(m_River, 0.8, true) || !CheckSelectedGeometry(m_SecondRiver, 0.35, false) || !CheckExclusionGeometry(owner.GetWorld()))
				return;
		}
		super.ObserveClient(owner);
	}

	// Compare the sampled current with spline point order, deliberately not
	// with elevation. Unnatural rises must not override the authored direction.
	protected bool CheckSelectedGeometry(NS_RiverCurrentComponent controller, float speed, bool reverse)
	{
		RiverEntity river = controller.GetReferencedRiver();
		array<vector> points = {};
		array<float> widths = {};
		if (!river || controller.GetRiverCount() != 1 || controller.IsFlowReversed() != reverse || !river.GetCentralPolyline(points, widths, 1))
		{
			Fail("selected_river_reference_or_direction_missing");
			return false;
		}
		int samples;
		int bends;
		float minimumAlignment = 1;
		vector previous;
		for (int i = 1; i < points.Count(); i++)
		{
			vector position = vector.Lerp(points[i - 1], points[i], 0.5);
			vector velocity;
			if (!controller.SampleRiverVelocity(position, velocity))
				continue;
			if (Math.AbsFloat(velocity.Length() - speed) > 0.001)
			{
				Fail("manual_speed_changed_with_river_geometry");
				return false;
			}
			vector tangent = points[i] - points[i - 1];
			tangent[1] = 0;
			if (reverse)
				tangent = -tangent;
			vector direction = velocity.Normalized();
			minimumAlignment = Math.Min(minimumAlignment, vector.Dot(direction, tangent.Normalized()));
			if (previous.LengthSq() > 0.5 && vector.Dot(previous, direction) < 0.99)
				bends++;
			previous = direction;
			samples++;
		}
		Print(string.Format("NS_NET event=selected_river_geometry client=%1 reference=%2 speed=%3 reverse=%4 samples=%5 bends=%6 alignment=%7", Replication.IsClient(), river.GetName(), speed, reverse, samples, bends, minimumAlignment), LogLevel.NORMAL);
		if (samples < 10 || bends < 1 || minimumAlignment < 0.3)
		{
			Fail("selected_river_geometry_check_failed");
			return false;
		}
		return true;
	}

	protected bool CheckExclusionGeometry(BaseWorld world)
	{
		if (m_MissingRiver.GetReferencedRiver() || m_MissingRiver.GetRiverCount() != 0)
		{
			Fail("invalid_reference_selected_a_river");
			return false;
		}
		array<vector> points = {};
		array<float> widths = {};
		if (!m_UnselectedRiver.GetCentralPolyline(points, widths, 1))
		{
			Fail("unselected_river_geometry_missing");
			return false;
		}
		int samples;
		float bestDepth;
		for (int i = 1; i < points.Count(); i++)
		{
			vector position = vector.Lerp(points[i - 1], points[i], 0.5);
			float terrain = world.GetSurfaceY(position[0], position[2]);
			position[1] = terrain + 0.05;
			vector surface;
			EWaterSurfaceType kind;
			vector transform[4];
			vector extents;
			if (!ChimeraWorldUtils.TryGetWaterSurface(world, position, surface, kind, transform, extents) || kind != EWaterSurfaceType.WST_RIVER)
				continue;
			vector ignored;
			if (m_River.SampleRiverVelocity(surface, ignored) || m_SecondRiver.SampleRiverVelocity(surface, ignored) || m_MissingRiver.SampleRiverVelocity(surface, ignored))
			{
				Fail("unselected_river_received_current");
				return false;
			}
			samples++;
			float depth = surface[1] - terrain;
			if (depth > bestDepth)
			{
				bestDepth = depth;
				m_UnselectedSite = surface - Vector(0, 0.05, 0);
			}
		}
		Print(string.Format("NS_NET event=unselected_river_excluded client=%1 samples=%2 best_depth=%3", Replication.IsClient(), samples, bestDepth), LogLevel.NORMAL);
		if (samples < 10 || bestDepth < 0.2)
		{
			Fail("unselected_river_samples_missing");
			return false;
		}
		return true;
	}

	protected void RunPreflight(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_iExclusionSite < 0)
		{
			m_River.SetRiverSpeed(0.8);
			if (!CheckSelectedGeometry(m_River, 0.8, false))
				return;
			// Reverse at runtime to exercise replication of the manual setting.
			m_River.SetReverseFlow(true);
			if (!CheckSelectedGeometry(m_River, 0.8, true) || !CheckSelectedGeometry(m_SecondRiver, 0.35, false) || !CheckExclusionGeometry(owner.GetWorld()))
				return;
			m_iExclusionSite = 0;
			StartExclusionSite(now);
			return;
		}
		if (now - m_fExclusionStart >= 2 && m_Buoyancy.IsInWater())
			m_iExclusionWetSamples++;
		if (now - m_fExclusionStart < 5)
			return;
		int delta = m_River.GetAppliedImpulseCount() - m_iExclusionImpulses;
		vector ignored;
		bool eligible = m_River.SampleRiverVelocity(m_Target.GetOrigin(), ignored);
		Print(string.Format("NS_NET event=river_exclusion site=%1 wet=%2 river_eligible=%3 river_impulses=%4 ocean_impulses=%5 wet_samples=%6 position=%7", m_iExclusionSite, m_Buoyancy.IsInWater(), eligible, delta, m_Ocean.GetAppliedImpulseCount(), m_iExclusionWetSamples, m_Target.GetOrigin()), LogLevel.NORMAL);
		if (m_iExclusionWetSamples < 30)
		{
			Fail("river_exclusion_body_not_wet");
			return;
		}
		if (eligible || delta != 0 || m_SecondRiver.GetAppliedImpulseCount() != 0 || m_MissingRiver.GetAppliedImpulseCount() != 0)
		{
			Fail("river_current_leaked_outside_selected_river");
			return;
		}
		m_iExclusionSite++;
		if (m_iExclusionSite < 4)
		{
			StartExclusionSite(now);
			return;
		}
		if (m_Ocean.GetAppliedImpulseCount() <= 0)
		{
			Fail("independent_ocean_controller_not_active");
			return;
		}
		m_River.SetRiverSpeed(0);
		NS_TrialUtils.ResetBody(m_Target, Vector(9382.135, 44.15, 1899.973));
		// The shared creek is raised two metres so the sphere clears the bed.
		float depth = RiverDepthAt(owner.GetWorld(), m_Target.GetOrigin());
		if (depth < 1)
		{
			Fail(string.Format("selected_creek_too_shallow depth=%1", depth.ToString(-1, 2)));
			return;
		}
		vector surface;
		EWaterSurfaceType kind;
		if (!NS_CurrentComponent.QueryWaterSurface(owner.GetWorld(), m_Target.GetOrigin(), surface, kind) || kind != EWaterSurfaceType.WST_RIVER)
		{
			Fail("selected_creek_current_query_failed");
			return;
		}
		m_iOceanBeforeMain = m_Ocean.GetAppliedImpulseCount();
		m_bPreflightDone = true;
		Print(string.Format("NS_NET event=river_preflight_complete depth=%1", depth.ToString(-1, 2)), LogLevel.NORMAL);
	}

	protected static float RiverDepthAt(BaseWorld world, vector position)
	{
		float terrain = world.GetSurfaceY(position[0], position[2]);
		vector probe = Vector(position[0], Math.Max(position[1] - 0.5, terrain + 0.05), position[2]);
		vector surface;
		EWaterSurfaceType kind;
		vector transform[4];
		vector extents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, kind, transform, extents) || kind != EWaterSurfaceType.WST_RIVER)
			return 0;
		return surface[1] - terrain;
	}

	protected void StartExclusionSite(float now)
	{
		if (m_iExclusionSite == 0)
			NS_TrialUtils.ResetBody(m_Target, Vector(4538.009, 50.66, 5966.685));
		else if (m_iExclusionSite == 1)
			NS_TrialUtils.ResetBody(m_Target, Vector(5098.603, 35.97, 11372.979));
		else if (m_iExclusionSite == 2)
			NS_TrialUtils.ResetBody(m_Target, Vector(1232, -0.05, 6900));
		else
			NS_TrialUtils.ResetBody(m_Target, m_UnselectedSite);
		m_iExclusionImpulses = m_River.GetAppliedImpulseCount();
		m_iExclusionWetSamples = 0;
		m_fExclusionStart = now;
	}
}
