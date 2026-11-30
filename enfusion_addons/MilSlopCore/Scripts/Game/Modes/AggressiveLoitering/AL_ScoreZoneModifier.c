enum AL_EScoreZoneContestPolicy
{
	EACH_TEAM_SCORES = 0,
	UNCONTESTED_ONLY
}

enum AL_EScoreZoneScoringMode
{
	PER_MEMBER = 0,
	PER_TEAM
}

[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Modifiers", description: "Adds points each second for eligible living team members inside this closed polygon. Place beneath an AL matchup.")]
class AL_ScoreZoneModifierComponentClass : AL_MatchModifierComponentClass {}

class AL_ScoreZoneModifierComponent : AL_MatchModifierComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Per Member multiplies the rate by eligible occupants. Per Team awards the rate once per eligible team with at least one occupant.", "", ParamEnumArray.FromEnum(AL_EScoreZoneScoringMode), category: "AL Modifier/Scoring Zone")]
	protected AL_EScoreZoneScoringMode m_eScoringMode;
	[Attribute("1", UIWidgets.EditBox, "Extra points each second, per eligible member or per occupied team according to Scoring Mode.", "1 1000 1", category: "AL Modifier/Scoring Zone")]
	protected int m_iPointsPerSecond;
	[Attribute("1", UIWidgets.CheckBox, "Human-controlled living characters earn points and contest the zone.", category: "AL Modifier/Scoring Zone")]
	protected bool m_bCountHumans;
	[Attribute("1", UIWidgets.CheckBox, "AL-managed living bots earn points and contest the zone.", category: "AL Modifier/Scoring Zone")]
	protected bool m_bCountBots;
	[Attribute("0", UIWidgets.ComboBox, "Each team scores independently, or nobody scores while eligible members of multiple teams occupy the polygon.", "", ParamEnumArray.FromEnum(AL_EScoreZoneContestPolicy), category: "AL Modifier/Scoring Zone")]
	protected AL_EScoreZoneContestPolicy m_eContestPolicy;

	override AL_MatchModifier Build(out string failureReason)
	{
		failureReason = "";
		if (m_iPointsPerSecond < 1 || m_iPointsPerSecond > 1000
			|| (m_eScoringMode != AL_EScoreZoneScoringMode.PER_MEMBER
				&& m_eScoringMode != AL_EScoreZoneScoringMode.PER_TEAM)
			|| (!m_bCountHumans && !m_bCountBots)
			|| (m_eContestPolicy != AL_EScoreZoneContestPolicy.EACH_TEAM_SCORES
				&& m_eContestPolicy != AL_EScoreZoneContestPolicy.UNCONTESTED_ONLY))
		{
			failureReason = "Scoring zone requires 1-1000 points, an eligible participant type, and valid scoring and contest policies";
			return null;
		}
		RV_ZonePolygon polygon;
		if (!RV_PolygonFootprint.BuildShape(PolylineShapeEntity.Cast(GetOwner()), polygon))
		{
			failureReason = "Scoring zone requires a valid closed polygon with at least three points";
			return null;
		}
		AL_ScoreZoneSmokeComponent smoke = AL_ScoreZoneSmokeComponent.Cast(GetOwner().FindComponent(AL_ScoreZoneSmokeComponent));
		if (smoke)
			smoke.ValidateAuthoring();
		AL_ScoreZoneModifier modifier = new AL_ScoreZoneModifier();
		modifier.Configure(polygon.CreateSnapshot(), m_iPointsPerSecond,
			m_bCountHumans, m_bCountBots, m_eContestPolicy, m_eScoringMode);
		return modifier;
	}
}

class AL_ScoreZoneModifier : AL_MatchModifier
{
	protected ref RV_ZoneShape m_Shape;
	protected int m_iPoints;
	protected bool m_bHumans;
	protected bool m_bBots;
	protected AL_EScoreZoneContestPolicy m_eContestPolicy;
	protected AL_EScoreZoneScoringMode m_eScoringMode;
	protected float m_fNextTick;

	void Configure(RV_ZoneShape shape, int points, bool humans, bool bots,
		AL_EScoreZoneContestPolicy contestPolicy, AL_EScoreZoneScoringMode scoringMode)
	{
		m_Shape = shape;
		m_iPoints = points;
		m_bHumans = humans;
		m_bBots = bots;
		m_eContestPolicy = contestPolicy;
		m_eScoringMode = scoringMode;
	}
	override void BeginLive(float startedAt) { m_fNextTick = startedAt + 1; }
	override void AccumulateScores(AL_TeamScoreComponent score, float now, float deadline, map<string, int> awards)
	{
		float sampleAt = Math.Min(now, deadline);
		if (sampleAt < m_fNextTick) return;
		// Keep ticks aligned to LIVE. After a stall, sample once; current occupants
		// cannot claim missed ticks for which no occupancy was observed.
		m_fNextTick += Math.Floor(sampleAt - m_fNextTick) + 1;
		map<string, int> counts = new map<string, int>();
		array<ref AL_MatchParticipant> participants = {};
		score.CollectLiveParticipants(participants);
		foreach (AL_MatchParticipant participant : participants)
		{
			if ((participant.m_bHuman && !m_bHumans) || (!participant.m_bHuman && !m_bBots)) continue;
			if (!m_Shape.Contains(participant.m_vPosition)) continue;
			string team = participant.m_sTeam;
			counts.Set(team, counts.Get(team) + 1);
		}
		if (m_eContestPolicy == AL_EScoreZoneContestPolicy.UNCONTESTED_ONLY && counts.Count() != 1) return;
		foreach (string team, int count : counts)
		{
			int multiplier = 1;
			if (m_eScoringMode == AL_EScoreZoneScoringMode.PER_MEMBER) multiplier = count;
			awards.Set(team, awards.Get(team) + multiplier * m_iPoints);
		}
	}
}
