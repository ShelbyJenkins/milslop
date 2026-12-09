// Replicates each competitor's place and position on a line below the match
// clock, such as progress along the race's track, and draws them on the
// shared match card.
[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Replicates individual or team standings and draws them as a line below the match clock.")]
class MS_StandingsLineComponentClass : SCR_BaseGameModeComponentClass {}

class MS_StandingsLineComponent : SCR_BaseGameModeComponent
{
	// Positions replicate as an integer share of the line out of this scale.
	static const int POSITION_SCALE = 10000;

	[Attribute("{A17C9F0B2D4E6F81}UI/layouts/MS_MatchHUD.layout", UIWidgets.ResourceNamePicker, "Shared match card layout. The standings line draws below the clock.", "layout", category: "Mil Slop/Standings")]
	protected ResourceName m_rLayout;
	[Attribute("{D6492C78E5B14A03}UI/layouts/MS_StandingsResults.layout", UIWidgets.ResourceNamePicker, "Final podium and the viewer's place when a mode publishes results.", "layout", category: "Mil Slop/Standings")]
	protected ResourceName m_rResultsLayout;

	[RplProp()]
	protected bool m_bActive;
	[RplProp()]
	protected bool m_bScoreLine;
	// Parallel per-competitor arrays: player ID (zero for a bot), packed dot
	// color, position from the left end (0) to the right end (POSITION_SCALE),
	// place (1 for the leader), and marks passed.
	[RplProp()]
	protected ref array<int> m_aPlayerIds = {};
	[RplProp()]
	protected ref array<int> m_aColors = {};
	[RplProp()]
	protected ref array<int> m_aPositions = {};
	[RplProp()]
	protected ref array<int> m_aPlaces = {};
	[RplProp()]
	protected ref array<int> m_aMarksPassed = {};
	// Position of each mark, such as the race's checkpoints, in order.
	[RplProp()]
	protected ref array<int> m_aMarks = {};
	// Team keys when the competitors are teams. Their line draws on the team mode's match card.
	[RplProp()]
	protected ref array<string> m_aTeams = {};
	// Names are sent only with the final standings, in competitor order.
	[RplProp()]
	protected ref array<string> m_aResultNames = {};
	[RplProp()]
	protected string m_sResultDetail;
	// The callback lives on the final property so proxies consume one complete update.
	[RplProp(onRplName: "OnStandingsReplicated")]
	protected int m_iRevision;

	// Authority only: each competitor's dot color, resolved once per match.
	protected ref map<string, int> m_mColors = new map<string, int>();
	// Keep names across deaths, disconnects and a finished bot's body takeover.
	protected ref map<string, string> m_mNames = new map<string, string>();
	protected MS_DeploymentStateComponent m_State;
	protected ref MS_MatchHUD m_HUD;
	protected bool m_bScoreLineHUD;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_State = MS_DeploymentStateComponent.Cast(owner.FindComponent(MS_DeploymentStateComponent));
		if (!m_State)
			Print("MS_UI event=standings_unavailable reason=missing_deployment_state", LogLevel.ERROR);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		// A late joiner can receive live standings before its HUD can exist.
		OnStandingsReplicated();
	}

	override void OnGameEnd()
	{
		StopHUD();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		StopHUD();
		super.OnDelete(owner);
	}

	// Authority only. All but the marks are parallel and indexed by competitor.
	void Publish(notnull array<MS_Participant> competitors, notnull array<int> positions,
		notnull array<int> places, notnull array<int> marksPassed, notnull array<int> marks,
		bool scoreLine = false, bool results = false, string resultDetail = "")
	{
		m_bActive = true;
		m_bScoreLine = scoreLine;
		m_sResultDetail = resultDetail;
		m_aPlayerIds.Clear();
		m_aColors.Clear();
		m_aTeams.Clear();
		m_aResultNames.Clear();
		foreach (MS_Participant competitor : competitors)
		{
			int packedColor = GetParticipantColor(competitor);
			string name = GetParticipantName(competitor, m_aPlayerIds.Count() + 1);
			m_aPlayerIds.Insert(competitor.m_iPlayerId);
			m_aColors.Insert(packedColor);
			if (results) m_aResultNames.Insert(name);
		}
		m_aPositions.Copy(positions);
		m_aPlaces.Copy(places);
		m_aMarksPassed.Copy(marksPassed);
		m_aMarks.Copy(marks);
		m_iRevision++;
		Replication.BumpMe();
		OnStandingsReplicated();
	}

	// Authority only. The competitors are teams, drawn in their team colors.
	void PublishTeams(notnull array<string> teams, notnull array<int> positions, notnull array<int> places)
	{
		m_bActive = true;
		m_bScoreLine = false;
		m_aPlayerIds.Clear();
		m_aColors.Clear();
		m_aMarksPassed.Clear();
		m_aMarks.Clear();
		m_aResultNames.Clear();
		m_sResultDetail = "";
		m_aTeams.Copy(teams);
		SL_TeamSelectionComponent selection = SL_TeamSelectionComponent.GetInstance();
		foreach (string team : teams)
		{
			int packedColor;
			if (!selection || !selection.TryGetTeamDisplayColor(team, packedColor))
			{
				PrintFormat("MS_UI event=color_unavailable team=%1", team, level: LogLevel.ERROR);
				packedColor = Color.WHITE;
			}
			m_aColors.Insert(packedColor);
		}
		m_aPositions.Copy(positions);
		m_aPlaces.Copy(places);
		m_iRevision++;
		Replication.BumpMe();
		OnStandingsReplicated();
	}

	// Authority only. A competitor who takes over another's place, such as a
	// player taking over a bot's driver, keeps that place's color.
	int InheritColor(notnull MS_Participant previous, notnull MS_Participant current)
	{
		int packedColor = GetParticipantColor(previous);
		m_mColors.Set(current.m_sId, packedColor);
		return packedColor;
	}

	int GetParticipantColor(notnull MS_Participant competitor)
	{
		int packedColor;
		if (!m_mColors.Find(competitor.m_sId, packedColor))
		{
			packedColor = ResolveColor(competitor);
			m_mColors.Set(competitor.m_sId, packedColor);
		}
		return packedColor;
	}

	// Authority only.
	void Clear()
	{
		if (!m_bActive)
			return;
		m_bActive = false;
		m_bScoreLine = false;
		m_aPlayerIds.Clear();
		m_aColors.Clear();
		m_aPositions.Clear();
		m_aPlaces.Clear();
		m_aMarksPassed.Clear();
		m_aMarks.Clear();
		m_aTeams.Clear();
		m_aResultNames.Clear();
		m_sResultDetail = "";
		m_mColors.Clear();
		m_mNames.Clear();
		m_iRevision++;
		Replication.BumpMe();
		OnStandingsReplicated();
	}

	bool HasStandings() { return m_bActive; }
	int GetRevision() { return m_iRevision; }
	int GetCompetitorCount() { return m_aPlaces.Count(); }
	int GetLeader() { return m_aPlaces.Find(1); }
	int GetPlace(int competitor) { return m_aPlaces[competitor]; }
	int GetPackedColor(int competitor) { return m_aColors[competitor]; }
	bool HasResults() { return !m_aResultNames.IsEmpty() && m_aResultNames.Count() == m_aPlaces.Count(); }
	int FindPlace(int place) { return m_aPlaces.Find(place); }
	string GetResultName(int competitor) { return m_aResultNames[competitor]; }
	string GetResultDetail() { return m_sResultDetail; }
	ResourceName GetResultsLayout() { return m_rResultsLayout; }

	float GetPosition(int competitor)
	{
		float position = m_aPositions[competitor];
		return position / POSITION_SCALE;
	}

	int GetMarkCount() { return m_aMarks.Count(); }

	float GetMarkPosition(int mark)
	{
		float position = m_aMarks[mark];
		return position / POSITION_SCALE;
	}

	bool HasPassedMark(int competitor, int mark) { return m_aMarksPassed[competitor] > mark; }

	// The competitor index of a connected player, or of their team; -1 without one.
	int FindCompetitor(int playerId)
	{
		if (playerId <= 0)
			return -1;
		if (m_aTeams.IsEmpty())
			return m_aPlayerIds.Find(playerId);
		Faction faction = SCR_FactionManager.SGetPlayerFaction(playerId);
		if (!faction)
			return -1;
		return m_aTeams.Find(faction.GetFactionKey());
	}

	protected string GetParticipantName(MS_Participant competitor, int number)
	{
		string name;
		if (m_mNames.Find(competitor.m_sId, name))
			return name;
		if (competitor.m_iPlayerId > 0)
			name = GetGame().GetPlayerManager().GetPlayerName(competitor.m_iPlayerId);
		else if (competitor.m_Actor)
		{
			CharacterIdentityComponent identity = CharacterIdentityComponent.Cast(
				competitor.m_Actor.FindComponent(CharacterIdentityComponent));
			if (identity && identity.GetIdentity()) name = identity.GetIdentity().GetFullName();
		}
		if (name.IsEmpty()) return string.Format("Racer %1", number);
		m_mNames.Set(competitor.m_sId, name);
		return name;
	}

	// A competitor's dot uses their identity color: a human's profile color, or
	// the color this round gave the bot. White stands in when it is missing.
	protected int ResolveColor(MS_Participant competitor)
	{
		int packedColor;
		if (competitor.m_iPlayerId <= 0)
		{
			MS_BotIdentityConsumerComponent bots = MS_BotIdentityConsumerComponent.Cast(GetOwner().FindComponent(MS_BotIdentityConsumerComponent));
			if (bots && bots.TryGetBotColor(competitor.m_sBotKey, packedColor))
				return packedColor;
			PrintFormat("MS_UI event=color_unavailable competitor=%1", competitor.m_sId, level: LogLevel.ERROR);
			return Color.WHITE;
		}
		OPZO_BodyIdentityComponent identities = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerConnectionState connection;
		if (identities)
			connection = identities.GetPlayerConnectionState(competitor.m_iPlayerId);
		if (connection && identities.TryGetProfileColor(connection.m_sPlayerIdentityId, packedColor))
			return packedColor;
		PrintFormat("MS_UI event=color_unavailable competitor=%1", competitor.m_sId, level: LogLevel.ERROR);
		return Color.WHITE;
	}

	protected void OnStandingsReplicated()
	{
		if (!m_bActive || !m_aTeams.IsEmpty())
		{
			StopHUD(true);
			return;
		}
		if (System.IsConsoleApp() || !m_State)
			return;
		if (m_HUD && m_bScoreLineHUD != m_bScoreLine)
			StopHUD();
		if (!m_HUD)
		{
			MS_MatchHUDContent content;
			if (m_bScoreLine) content = new MS_ScoreLineHUD(this);
			else content = new MS_StandingsLineHUD(this);
			m_bScoreLineHUD = m_bScoreLine;
			m_HUD = new MS_MatchHUD(new MS_StandingsLineHUDSource(this, m_State), m_rLayout, content);
			m_HUD.Start();
		}
		m_HUD.OnSnapshotChanged();
	}

	protected void StopHUD(bool holdResults = false)
	{
		if (m_HUD)
			m_HUD.Stop(holdResults);
		m_HUD = null;
	}
}
