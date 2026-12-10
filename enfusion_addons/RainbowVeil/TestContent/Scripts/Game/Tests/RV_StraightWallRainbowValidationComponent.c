// Functional loaded-world observations of production emitters and movement.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Native straight-wall RGB distance and movement authoring validation")]
class RV_StraightWallRainbowValidationComponentClass : SCR_BaseGameModeComponentClass {}

class RV_StraightWallRainbowValidationComponent : SCR_BaseGameModeComponent
{
	protected RV_PlayZoneComponent m_Provider;
	protected RV_CurtainSmokeComponent m_Smoke;
	protected RV_VeilMotionComponent m_Motion;
	protected ref array<string> m_aCases = {"rgb_short", "rgb_right", "rgb_long"};
	protected ref array<IEntity> m_aEntities = {};
	protected ref array<vector> m_aPositions = {};
	protected ref array<int> m_aColors = {};
	protected int m_iCase = -1;
	protected int m_iStage;
	protected int m_iStageStarted;
	protected int m_iBuildBefore;
	protected bool m_bFinished;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		GetGame().GetCallqueue().CallLater(Begin, 1000, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Begin);
			GetGame().GetCallqueue().Remove(Poll);
		}
		super.OnDelete(owner);
	}

	protected void Begin()
	{
		m_Provider = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		m_Smoke = RV_CurtainSmokeComponent.Cast(GetOwner().FindComponent(RV_CurtainSmokeComponent));
		m_Motion = RV_VeilMotionComponent.Cast(GetOwner().FindComponent(RV_VeilMotionComponent));
		if (System.IsConsoleApp() || !m_Provider || !m_Smoke || !m_Motion)
		{
			Fail("graphical_runtime_required");
			return;
		}
		NextCase();
	}

	protected void NextCase()
	{
		m_iCase++;
		m_iStage = 0;
		m_iStageStarted = System.GetTickCount();
		if (m_iCase == m_aCases.Count())
		{
			m_bFinished = true;
			Print("RV_WALL_RGB event=complete result=pass");
			return;
		}
		if (!m_Provider.SelectZoneById(m_aCases[m_iCase]))
		{
			Fail("selection");
			return;
		}
		GetGame().GetCallqueue().CallLater(Poll, 250, false);
	}

	protected void Poll()
	{
		if (m_bFinished)
			return;
		if (System.GetTickCount() - m_iStageStarted > 40000)
		{
			Fail("stage_timeout");
			return;
		}
		GetGame().GetCallqueue().CallLater(Poll, 250, false);
		if (!m_Smoke.IsSmokeInitialized() || m_Smoke.IsBuildPending()
			|| m_Smoke.GetRootSpawnFailureCount() > 0)
			return;
		array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.IsEmpty() || System.GetTickCount() - m_iStageStarted < 2500)
			return;
		if (m_iStage == 1)
		{
			if (occurrences.Count() != m_aEntities.Count())
			{
				Fail("moving_count_changed");
				return;
			}
			if (occurrences[0].GetEntity().GetOrigin()[2] - m_aPositions[0][2] < 9.99)
				return;
			foreach (int index, RV_CurtainRainbowOccurrenceDiagnostics moving : occurrences)
			{
				if (moving.GetEntity() != m_aEntities[index] || ColorKey(moving) != m_aColors[index]
					|| vector.Distance(moving.GetEntity().GetOrigin(), m_aPositions[index] + Vector(0, 0, 10)) > 0.05)
				{
					Fail("moving_identity_position_or_color");
					return;
				}
			}
			m_Provider.GetActiveVeilDescriptor().m_fRGBCycleDistance = 200;
			m_iBuildBefore = m_Smoke.GetBuildCount();
			m_Smoke.RequestRebuild();
			m_iStage = 2;
			m_iStageStarted = System.GetTickCount();
			return;
		}
		if (m_iStage == 2 && m_Smoke.GetBuildCount() <= m_iBuildBefore)
			return;
		if (!ObserveColors(occurrences))
			return;
		if (m_iCase == 0 && m_iStage == 0)
		{
			m_aEntities.Clear();
			m_aPositions.Clear();
			m_aColors.Clear();
			foreach (RV_CurtainRainbowOccurrenceDiagnostics initial : occurrences)
			{
				m_aEntities.Insert(initial.GetEntity());
				m_aPositions.Insert(initial.GetEntity().GetOrigin());
				m_aColors.Insert(ColorKey(initial));
			}
			float speedMetresPerSecond;
			float duration;
			string reason;
			if (!m_Motion.CheckStraightWallMovement(speedMetresPerSecond, duration, reason)
				|| Math.AbsFloat(speedMetresPerSecond - 2) > 0.001 || Math.AbsFloat(duration - 5) > 0.001
				|| !m_Motion.TriggerStraightWallMovement())
			{
				Fail("authored_duration_or_trigger_" + reason);
				return;
			}
			m_iStage = 1;
			m_iStageStarted = System.GetTickCount();
			return;
		}
		GetGame().GetCallqueue().Remove(Poll);
		NextCase();
	}

	protected int ColorKey(RV_CurtainRainbowOccurrenceDiagnostics occurrence)
	{
		return (occurrence.GetRed() << 16) | (occurrence.GetGreen() << 8) | occurrence.GetBlue();
	}

	protected bool ObserveColors(notnull array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences)
	{
		if (occurrences.Count() < 2)
		{
			Fail("occurrence_count_" + occurrences.Count());
			return false;
		}
		array<vector> wallEnds = {};
		m_Provider.GetZoneShape().GetStraightBoundarySegments(wallEnds);
		vector colorStart = wallEnds[0];
		if (!m_Provider.GetActiveVeilDescriptor().m_bLineInsideIsLeft) colorStart = wallEnds[1];
		float cycle = m_Provider.GetActiveVeilDescriptor().m_fRGBCycleDistance;
		array<int> colors = {};
		foreach (RV_CurtainRainbowOccurrenceDiagnostics occurrence : occurrences)
		{
			TW_ChromaticSmokeEmitterComponent emitter = occurrence.GetEmitter();
			if (!occurrence.GetEntity() || !emitter || !emitter.IsInitialized() || !emitter.IsEmissionRequested())
				return false;
			TW_StaticSmokeSelection selection = emitter.GetSelectedColor();
			int red, green, blue;
			if (!selection) return false;
			selection.GetResolvedRGB(red, green, blue);
			if (red != occurrence.GetRed() || green != occurrence.GetGreen() || blue != occurrence.GetBlue())
			{
				Fail("emitter_color_mismatch");
				return false;
			}
			if (colors.Find(ColorKey(occurrence)) < 0)
				colors.Insert(ColorKey(occurrence));
			float expectedDistance = occurrence.GetAnchorPosition()[0] - colorStart[0];
			if (Math.AbsFloat(occurrence.GetDistance() - expectedDistance) > 0.01 || occurrence.GetCycleDistance() != cycle)
			{
				Fail("authored_distance_or_cycle");
				return false;
			}
			if (Math.AbsFloat(expectedDistance) < 0.01 && ColorKey(occurrence) != 0xFF0000)
			{
				Fail("first_expanded_end_not_red");
				return false;
			}
			foreach (RV_CurtainRainbowOccurrenceDiagnostics other : occurrences)
			{
				float turns = (other.GetDistance() - occurrence.GetDistance()) / cycle;
				if (turns > 0.5 && Math.AbsFloat(turns - Math.Round(turns)) < 0.00001
					&& ColorKey(other) != ColorKey(occurrence))
				{
					Fail("cycle_did_not_repeat");
					return false;
				}
			}
		}
		if (colors.Count() < 2)
		{
			Fail("missing_color_coverage");
			return false;
		}
		return true;
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		GetGame().GetCallqueue().Remove(Poll);
		PrintFormat("RV_WALL_RGB event=failed case=%1 stage=%2 reason=%3", m_iCase, m_iStage, reason, level: LogLevel.ERROR);
	}
}
