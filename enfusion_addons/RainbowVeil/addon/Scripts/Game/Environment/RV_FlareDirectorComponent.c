// Server-authoritative TastyWax mortar flares along one curtain wall. The RGB
// smoke's layout fits and colors the points. A point drops a flare while a live
// player is in range, and again after every refresh interval. Flares replicate,
// so this runs on the authority only.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Drops RGB mortar flares along a curtain wall near players")]
class RV_FlareDirectorComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_FlareDirectorComponent : RV_RuntimeRuleComponent
{
	protected static const int RV_FLARE_TICK_MS = 1000;
	// TastyWax reads a deployment height of zero or less as its stock 75 m.
	protected static const float RV_FLARE_MINIMUM_DEPLOY_HEIGHT = 0.1;

	protected ref RV_CurtainFlareConfiguration m_Settings;
	protected int m_iMaximumPoints;
	protected ref array<ref RV_BoundarySmokeAnchor> m_aPoints = {};
	// Per point, whether it has dropped and the tick of its last drop. Elapsed
	// time, not a deadline, so the wait survives the tick count wrapping.
	protected ref array<bool> m_aHasDropped = {};
	protected ref array<int> m_aLastDropTicks = {};
	protected ref RV_ZoneShape m_LayoutShape;
	protected int m_iLayoutSerial = -1;
	protected ref array<IEntity> m_aDrops = {};
	protected ref array<vector> m_aPlayerPositions = {};

	override protected bool ShouldRunOnThisMachine() { return Replication.IsServer(); }

	override protected string GetRuleLogTag() { return "RV_FLARE"; }

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		RV_CurtainSmokeConfiguration smoke = configuration.GetCurtainSmoke();
		m_Settings = smoke.GetFlares();
		m_iMaximumPoints = smoke.GetMaximumOccurrences();
		return configuration.GetEnvironmentEnabled() && m_Settings && m_Settings.GetEnabled();
	}

	override protected bool StartRule(out string retryReason)
	{
		if (!m_PlayZone.IsReady())
		{
			retryReason = "play_zone_not_ready";
			return false;
		}

		GetGame().GetCallqueue().CallLater(DropDueFlares, RV_FLARE_TICK_MS, true);
		return true;
	}

	override protected void StopRule(string reason)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(DropDueFlares);

		foreach (IEntity drop : m_aDrops)
		{
			if (drop && !drop.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(drop);
		}

		m_aDrops.Clear();
		m_aPoints.Clear();
		m_aHasDropped.Clear();
		m_aLastDropTicks.Clear();
		m_LayoutShape = null;
		m_iLayoutSerial = -1;
	}

	protected void DropDueFlares()
	{
		if (!m_bRunning)
			return;

		// A drop entity deletes itself once its flare has burned out.
		for (int index = m_aDrops.Count() - 1; index >= 0; index--)
		{
			if (!m_aDrops[index] || m_aDrops[index].IsDeleted())
				m_aDrops.Remove(index);
		}

		float range = m_Settings.GetPlayerRange();
		if (range > 0)
		{
			RV_BoundaryRuntime.GetLivePlayerPositions(m_aPlayerPositions);
			if (m_aPlayerPositions.IsEmpty())
				return;
		}

		RefreshLayout();
		BaseWorld world = m_Owner.GetWorld();
		int tick = System.GetTickCount();
		int refreshMs = Math.Round(m_Settings.GetRefreshIntervalSeconds() * 1000);

		foreach (int index, RV_BoundarySmokeAnchor point : m_aPoints)
		{
			bool waiting = m_aHasDropped[index] && (refreshMs <= 0 || tick - m_aLastDropTicks[index] < refreshMs);
			if (waiting || !IsPlayerInRange(point.PresentationPosition, range))
				continue;

			m_aHasDropped[index] = true;
			m_aLastDropTicks[index] = tick;
			vector ground = point.PresentationPosition;
			ground[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(world, ground);
			int red;
			int green;
			int blue;
			ResolveColor(point, red, green, blue);
			TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Drop(ground, red, green, blue,
				Math.Max(point.PresentationPosition[1] - ground[1], RV_FLARE_MINIMUM_DEPLOY_HEIGHT));
			if (!drop)
			{
				PrintFormat("RV_FLARE event=drop_failed point=%1 position=%2", index, ground, level: LogLevel.ERROR);
				continue;
			}

			m_aDrops.Insert(drop.GetOwner());
		}
	}

	// Fits the points to the wall once per snapshot. A straight wall that only
	// moved carries its points along instead, and a refit keeps each point's
	// next drop time by index, so neither makes a point drop early.
	protected void RefreshLayout()
	{
		RV_ZoneQuery query;
		if (!m_PlayZone.AcquireQuery(query) || !query.IsValid() || query.GetSnapshotSerial() == m_iLayoutSerial)
			return;

		int serial = query.GetSnapshotSerial();
		RV_ZoneShape shape = query.GetShape();
		RV_ZoneShape previousShape = m_LayoutShape;
		m_LayoutShape = shape;
		m_iLayoutSerial = serial;

		BaseWorld world = m_Owner.GetWorld();
		RV_CurtainLayoutResult layout;
		string failure;
		if (!RV_CurtainLayoutResolver.ResolveRevision(m_PlayZone, serial, shape, world,
			RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZone), layout, failure))
		{
			m_aPoints.Clear();
			PrintFormat("RV_FLARE event=layout_unavailable reason=%1 snapshot=%2", failure, serial, level: LogLevel.ERROR);
			return;
		}

		vector delta;
		if (!m_aPoints.IsEmpty() && RV_StraightWallTranslation.ResolveDelta(previousShape, shape, delta))
		{
			foreach (RV_BoundarySmokeAnchor point : m_aPoints)
			{
				point.Position = point.Position + delta;
				vector position;
				RV_CurtainSmokePlacement.ResolveLocalOffsetPosition(point, m_Settings.GetOffset(),
					m_Settings.GetPlaceAtCurtainTop(), true, layout.WallTopY, position, world);
				point.PresentationPosition = position;
			}
			return;
		}

		array<vector> wallLoop = layout.InnerLoop;
		if (m_Settings.GetWallReference() == RV_ECurtainSmokeWallReference.OUTER_WALL)
			wallLoop = layout.OuterLoop;
		if (!RV_CurtainSmokeAnchorLayout.BuildRGBAnchors(m_Settings, RV_CurtainSmokeAnchorLayout.CreateWallShape(wallLoop),
			m_PlayZone, world, m_iMaximumPoints, serial, true, layout.WallTopY, m_aPoints))
			PrintFormat("RV_FLARE event=layout points=%1 refreshSeconds=%2 playerRange=%3 snapshot=%4", m_aPoints.Count(),
				m_Settings.GetRefreshIntervalSeconds(), m_Settings.GetPlayerRange(), serial, level: LogLevel.ERROR);
		m_aHasDropped.Resize(m_aPoints.Count());
		m_aLastDropTicks.Resize(m_aPoints.Count());
	}

	protected bool IsPlayerInRange(vector position, float range)
	{
		if (range <= 0)
			return true;

		foreach (vector playerPosition : m_aPlayerPositions)
		{
			if (vector.DistanceXZ(playerPosition, position) <= range)
				return true;
		}

		return false;
	}

	// The smoke's position-to-hue rule without its palette tiers: a flare light takes any RGB.
	protected void ResolveColor(RV_BoundarySmokeAnchor point, out int red, out int green, out int blue)
	{
		float phase = point.RainbowSequenceIndex;
		phase /= m_aPoints.Count();
		if (point.RainbowCycleDistance > 0)
			phase = point.RainbowDistance / point.RainbowCycleDistance;
		TW_RainbowColor.GetRgb255ForHue(phase * 360, m_Settings.GetSaturation(), m_Settings.GetValue(), red, green, blue);
	}
}
