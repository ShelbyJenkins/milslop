// Standings optionally supply a final podium and the viewer's remaining place.
class MS_StandingsLineHUDSource : MS_MatchHUDSource
{
	protected MS_StandingsLineComponent m_Standings;
	protected MS_DeploymentStateComponent m_State;
	protected string m_sResultLabels;
	protected string m_sResultCaption;
	protected int m_iResultRevision = -1;
	protected int m_iResultPlayerId = -1;

	void MS_StandingsLineHUDSource(MS_StandingsLineComponent standings, MS_DeploymentStateComponent state)
	{
		m_Standings = standings;
		m_State = state;
	}

	override bool IsInitialized() { return m_Standings.HasStandings(); }
	override int GetMatchPhase() { return m_State.GetMatchPhase(); }
	override int GetMatchSequence() { return m_State.GetMatchSequence(); }
	override float GetSynchronizedTimeSeconds() { return m_State.GetSynchronizedTimeSeconds(); }

	override float GetDisplayedMatchSeconds(float now, out bool negative)
	{
		negative = false;
		if (m_State.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
			return 0;
		return Math.Max(m_State.GetPhaseEndsAtSeconds() - now, 0);
	}

	override bool TryGetResultCaption(out string caption)
	{
		caption = "";
		if (!m_Standings.HasResults())
			return !m_Standings.GetResultDetail().IsEmpty();
		PlayerController controller = GetGame().GetPlayerController();
		int playerId;
		if (controller) playerId = controller.GetPlayerId();
		int revision = m_Standings.GetRevision();
		if (revision == m_iResultRevision && playerId == m_iResultPlayerId)
		{
			caption = m_sResultCaption;
			return !caption.IsEmpty();
		}
		m_sResultLabels = "";
		for (int place = 1; place <= 3; place++)
		{
			int competitor = m_Standings.FindPlace(place);
			if (competitor < 0) continue;
			if (!caption.IsEmpty())
			{
				caption += "<br/>";
				m_sResultLabels += "<br/>";
			}
			m_sResultLabels += FormatPlace(place);
			caption += ColorResultText(competitor, m_Standings.GetResultName(competitor));
		}
		int player = m_Standings.FindCompetitor(playerId);
		if (player >= 0 && m_Standings.GetPlace(player) > 3)
		{
			m_sResultLabels += "<br/>" + FormatPlace(m_Standings.GetPlace(player));
			caption += "<br/>" + ColorResultText(player, m_Standings.GetResultName(player));
		}
		m_sResultCaption = caption;
		m_iResultRevision = revision;
		m_iResultPlayerId = playerId;
		return !caption.IsEmpty();
	}

	override string GetResultLabels() { return m_sResultLabels; }
	override string GetResultDetail() { return m_Standings.GetResultDetail(); }

	protected string FormatPlace(int place)
	{
		string suffix = "th";
		int lastTwo = place % 100;
		if (lastTwo < 11 || lastTwo > 13)
		{
			if (place % 10 == 1) suffix = "st";
			if (place % 10 == 2) suffix = "nd";
			if (place % 10 == 3) suffix = "rd";
		}
		return string.Format("%1%2", place, suffix);
	}

	protected string ColorResultText(int competitor, string text)
	{
		// Name punctuation must not become rich-text tags.
		text.Replace("<", "‹");
		text.Replace(">", "›");
		Color color = Color.FromInt(m_Standings.GetPackedColor(competitor));
		return string.Format("<color rgba='%1'>%2</color>", UIColors.FormatColor(color), text);
	}

	override ResourceName GetResultLayout() { return m_Standings.GetResultsLayout(); }
}

// Polygons in a canvas's physical pixels, drawn in the order they are added.
class MS_StandingsShape
{
	protected CanvasWidget m_Canvas;
	protected ref array<ref CanvasWidgetCommand> m_Commands = {};

	void MS_StandingsShape(CanvasWidget canvas) { m_Canvas = canvas; }

	void Begin() { m_Commands.Clear(); }

	void Add(int packedColor, notnull array<float> vertices)
	{
		// A clip can leave nothing to draw.
		if (vertices.Count() < 6)
			return;
		PolygonDrawCommand polygon = new PolygonDrawCommand();
		polygon.m_iColor = packedColor;
		polygon.m_Vertices = vertices;
		m_Commands.Insert(polygon);
	}

	void End() { m_Canvas.SetDrawCommands(m_Commands); }

	void DrawCapsule(int packedColor)
	{
		SizeLayoutWidget size = SizeLayoutWidget.Cast(m_Canvas.GetParent());
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		float width = workspace.DPIScale(size.GetWidthOverride());
		float height = workspace.DPIScale(size.GetHeightOverride());
		float radius = height * 0.5;
		array<float> vertices = {};
		// A circle and both bar caps use the same semicircle samples.
		for (int side = 0; side < 2; side++)
		{
			float center = width - radius;
			if (side == 1) center = radius;
			for (int step = 0; step <= 16; step++)
			{
				float angle = (-90 + side * 180 + step * 180.0 / 16) * Math.DEG2RAD;
				vertices.Insert(center + radius * Math.Cos(angle));
				vertices.Insert(radius + radius * Math.Sin(angle));
			}
		}
		Begin();
		Add(packedColor, vertices);
		End();
	}

	// The rail and the leader's arrow share 45-degree front edges.
	static array<float> MakeArrow(float left, float width, float height, bool roundedBack = false)
	{
		float tip = left + width;
		float shoulder = tip - height * 0.5;
		if (roundedBack)
		{
			float radius = Math.Min(4, height * 0.5);
			float corner = radius * 0.293;
			array<float> rail = {
				left + radius, 0, shoulder, 0, tip, height * 0.5,
				shoulder, height, left + radius, height,
				left + corner, height - corner, left, height - radius,
				left, radius, left + corner, corner
			};
			return rail;
		}
		array<float> vertices = {left, 0, shoulder, 0, tip, height * 0.5, shoulder, height, left, height};
		return vertices;
	}

	static array<float> MakeDiamond(float center, float size)
	{
		float half = size * 0.5;
		array<float> vertices = {center - half, half, center, 0, center + half, half, center, size};
		return vertices;
	}

	// The part of a convex polygon left of x = limit, wound the same way.
	static array<float> ClipRight(notnull array<float> vertices, float limit)
	{
		array<float> clipped = {};
		int count = vertices.Count() / 2;
		for (int index = 0; index < count; index++)
		{
			int next = (index + 1) % count;
			float x = vertices[index * 2];
			float y = vertices[index * 2 + 1];
			float nextX = vertices[next * 2];
			bool inside = x <= limit;
			if (inside)
			{
				clipped.Insert(x);
				clipped.Insert(y);
			}
			if (inside != (nextX <= limit))
			{
				clipped.Insert(limit);
				clipped.Insert(y + (vertices[next * 2 + 1] - y) * (limit - x) / (nextX - x));
			}
		}
		return clipped;
	}

	void Clear()
	{
		m_Canvas.SetDrawCommands(null);
		m_Canvas = null;
	}
}

// Standings rail with recessed checkpoint tips, in identity or team colors.
class MS_StandingsLineHUD : MS_MatchHUDContent
{
	protected static const float MARK_WIDTH = 2;
	protected static const float MARK_OVERHANG = 3;

	protected MS_StandingsLineComponent m_Standings;
	protected SizeLayoutWidget m_wRow;
	protected SizeLayoutWidget m_wRail;
	protected Widget m_wMarks;
	// The rail, fill, diamond and arrow share one canvas so their edges meet exactly.
	protected ref MS_StandingsShape m_Shape;
	protected TextWidget m_wPlace;
	protected ref array<Widget> m_aMarks = {};
	// The viewer's competitor index, or -1 when they are not competing.
	protected int m_iPlayer = -1;

	void MS_StandingsLineHUD(MS_StandingsLineComponent standings) { m_Standings = standings; }

	// A team mode's card, which hosts this line, redraws it when the standings change.
	override int GetMetadataRevision() { return m_Standings.GetRevision(); }

	override bool Bind(Widget root)
	{
		m_wRow = SizeLayoutWidget.Cast(root.FindAnyWidget("StandingsRow"));
		m_wRail = SizeLayoutWidget.Cast(root.FindAnyWidget("StandingsRail"));
		m_wMarks = root.FindAnyWidget("StandingsMarks");
		m_wPlace = TextWidget.Cast(root.FindAnyWidget("StandingsPlace"));
		CanvasWidget rail = CanvasWidget.Cast(root.FindAnyWidget("StandingsRailShape"));
		if (!m_wRow || !m_wRail || !m_wMarks || !m_wPlace || !rail)
			return false;
		m_Shape = new MS_StandingsShape(rail);
		return true;
	}

	override void Refresh(int sequence)
	{
		m_iPlayer = -1;
		PlayerController controller = GetGame().GetPlayerController();
		if (controller)
			m_iPlayer = m_Standings.FindCompetitor(controller.GetPlayerId());
		RefreshMarks();
		if (m_iPlayer >= 0)
			m_wPlace.SetText(string.Format("%1/%2", m_Standings.GetPlace(m_iPlayer), m_Standings.GetCompetitorCount()));
		else
			m_wPlace.SetText("");
	}

	protected void RefreshMarks()
	{
		int count = m_Standings.GetMarkCount();
		if (m_aMarks.Count() != count * 2)
			CreateMarks(count);
		foreach (int index, Widget mark : m_aMarks)
		{
			int checkpoint = index / 2;
			float position = m_Standings.GetMarkPosition(checkpoint);
			FrameSlot.SetAnchor(mark, GetProgressAnchor(position), 0.5);
			mark.SetVisible(position < 1);
			int packedColor = Color.FromRGBA(170, 176, 184, 255).PackToInt();
			if (m_iPlayer >= 0 && m_Standings.HasPassedMark(m_iPlayer, checkpoint))
				packedColor = Color.FromRGBA(255, 255, 255, 255).PackToInt();
			mark.SetColor(Color.FromInt(packedColor));
		}
	}

	// Reuse the widgets while each snapshot supplies their current positions.
	protected void CreateMarks(int count)
	{
		foreach (Widget previous : m_aMarks)
			previous.RemoveFromHierarchy();
		m_aMarks.Clear();
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		for (int index = 0; index < count; index++)
		{
			// Only protruding ends are drawn, so no tick shows through the translucent bar.
			for (int side = -1; side <= 1; side += 2)
			{
				Widget mark = workspace.CreateWidget(WidgetType.ImageWidgetTypeID,
					WidgetFlags.VISIBLE | WidgetFlags.BLEND | WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS,
					Color.FromInt(Color.WHITE), 0, m_wMarks);
				FrameSlot.SetAlignment(mark, 0.5, 0.5);
				FrameSlot.SetPosY(mark, side * (GetMarkerSize() + MARK_OVERHANG) * 0.5);
				FrameSlot.SetSize(mark, MARK_WIDTH, MARK_OVERHANG);
				m_aMarks.Insert(mark);
			}
		}
	}

	// The arrow and diamond are as long as the rail is tall.
	protected float GetMarkerSize() { return m_wRail.GetHeightOverride(); }

	protected float GetProgressAnchor(float position)
	{
		// Progress passes through the diamond's vertical tips and the arrow's body.
		return position * (1 - GetMarkerSize() * 0.5 / m_wRow.GetWidthOverride());
	}

	protected float GetDisplayPosition(int competitor)
	{
		float position = m_Standings.GetPosition(competitor);
		float width = GetGame().GetWorkspace().DPIScale(m_wRow.GetWidthOverride() - GetMarkerSize() * 0.5);
		// Only full progress may cover the finish's final pixel column.
		if (position < 1 && width > 0)
			position = Math.Min(position, 1 - 1 / width);
		return position;
	}

	// A competitor's marker centre in canvas pixels.
	protected float GetMarkerX(int competitor)
	{
		float units = GetMarkerSize() * 0.5 + GetProgressAnchor(GetDisplayPosition(competitor)) * m_wRow.GetWidthOverride();
		return GetGame().GetWorkspace().DPIScale(units);
	}

	// The fill and the leader's arrow share one translucent tint.
	protected int GetTint(int competitor)
	{
		Color color = Color.FromInt(m_Standings.GetPackedColor(competitor));
		color.SetA(0.7);
		return color.PackToInt();
	}

	override void SetGeometry(float width, float height, bool preparing)
	{
		m_wRow.SetVisible(!preparing);
		m_wPlace.SetVisible(!preparing && m_iPlayer >= 0);
		if (preparing)
			return;
		// A marker at the start reaches half its size before the rail.
		float overhang = GetMarkerSize() * 0.5;
		FrameSlot.SetPosX(m_wRail, -overhang);
		m_wRail.SetWidthOverride(m_wRow.GetWidthOverride() + overhang);
		m_wRow.Update();
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		float start = workspace.DPIScale(overhang);
		float finish = workspace.DPIScale(overhang + m_wRow.GetWidthOverride());
		float size = workspace.DPIScale(GetMarkerSize());
		array<float> rail = MS_StandingsShape.MakeArrow(start, finish - start, size, true);
		m_Shape.Begin();
		m_Shape.Add(Color.FromRGBA(255, 255, 255, 89).PackToInt(), rail);
		int leader = m_Standings.GetLeader();
		// The fill stops at the leader's translucent arrow rather than show through it.
		float arrowBack = finish;
		if (leader >= 0)
		{
			arrowBack = GetMarkerX(leader) - size * 0.5;
			m_Shape.Add(GetTint(leader), MS_StandingsShape.MakeArrow(arrowBack, size, size));
		}
		if (m_iPlayer >= 0)
		{
			float fill = Math.Min(GetMarkerX(m_iPlayer), arrowBack);
			if (fill > start)
				m_Shape.Add(GetTint(m_iPlayer), MS_StandingsShape.ClipRight(rail, fill));
			// A leader's diamond shows the runner-up instead.
			int diamond = m_iPlayer;
			if (diamond == leader)
				diamond = m_Standings.FindPlace(2);
			if (diamond >= 0)
				m_Shape.Add(m_Standings.GetPackedColor(diamond), MS_StandingsShape.MakeDiamond(GetMarkerX(diamond), size));
		}
		m_Shape.End();
	}

	override void Clear()
	{
		m_wRow = null;
		m_wRail = null;
		m_wMarks = null;
		if (m_Shape) m_Shape.Clear();
		m_Shape = null;
		m_wPlace = null;
		m_aMarks.Clear();
	}
}
