[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Team race HUD for ships. Draws each team's ship beside the standings line with its flood compartments, its engine rooms and whether its engine runs.")]
class MS_ShipStatusComponentClass : SCR_BaseGameModeComponentClass {}

// The server publishes the compartments here because a ship far from a player is not streamed to them.
class MS_ShipStatusComponent : SCR_BaseGameModeComponent
{
	protected static const int SLOTS = 2;
	protected static const int ENGINE_ON = 0x100;
	protected static const int ENGINE_ROOM = 0x10000;
	protected static const int RISING = 0x20000;
	protected static const int DRAINING = 0x40000;
	// A ship is drawn on a grid this high and scaled to its slot. The sizes below are in grid units.
	protected static const float HEIGHT = 36;
	// Upper edge of the hull from the transom to the bow tip; the lower edge mirrors it.
	protected static const ref array<float> HULL = {0, 6, 1, 3, 3, 1, 7, 0, 100, 0, 109, 2, 116, 6, 121, 10.5, 124.5, 15, 126, 18};
	protected static const float PAD = 2;
	protected static const float GAP = 2;
	protected static const float STRIP = 3;
	protected static const float ENGINE_LEFT = 12;
	protected static const float ENGINE_WIDTH = 14;
	protected static const float ENGINE_HEIGHT = 20;
	// How far a moving water front leads at its centre and trails at its sides.
	protected static const float FRONT = 2.5;
	protected static const int TANK = 0xCC000000;
	protected static const ref Color INTACT = new Color(0.94, 0.94, 0.94, 1);
	protected static const ref Color WATER = new Color(0.05, 0.45, 1, 1);

	[Attribute("{9FD57FA84A85F2C9}UI/layouts/HUD/MS_ShipStatusHUD.layout", UIWidgets.ResourceNamePicker, "One ship slot either side of the standings line.", "layout")]
	protected ResourceName m_rLayout;

	[RplProp()]
	protected int m_iSequence = -1;
	// One team key per ship.
	[RplProp()]
	protected ref array<string> m_aTeams = {};
	// Per ship: its compartment count, and ENGINE_ON while its engine runs.
	[RplProp()]
	protected ref array<int> m_aShips = {};
	// Per compartment: boat-local centre X and Z in metres.
	[RplProp()]
	protected ref array<float> m_aCentres = {};
	// Per compartment: damage percent, water percent in the second byte, ENGINE_ROOM, and RISING or DRAINING while its water moves.
	[RplProp()]
	protected ref array<int> m_aCells = {};
	// Changes with every publish: a proxy's callback runs only when its own property changed.
	[RplProp(onRplName: "OnStatusChanged")]
	protected int m_iRevision;

	// Server: each compartment's water at the last pass.
	protected ref array<float> m_aLevels = {};
	protected float m_fNextPublish;
	protected bool m_bChanged;
	protected bool m_bLayoutFailed;
	protected float m_fDrawnScale;
	protected int m_iDrawnMetadata;
	protected Widget m_wRoot;
	protected ref array<SizeLayoutWidget> m_aSlots = {};
	protected ref array<CanvasWidget> m_aCanvases = {};
	// A canvas keeps drawing the commands it was given.
	protected ref array<ref array<ref CanvasWidgetCommand>> m_aCommands = {};

	//! Server: every poll of a team race.
	void Publish(int sequence, notnull array<ref MS_TeamRacer> racers, float now)
	{
		if (sequence == m_iSequence && now < m_fNextPublish) return;
		m_fNextPublish = now + 0.5;
		if (sequence != m_iSequence) m_aLevels.Clear();
		array<string> keys = {};
		array<int> ships = {};
		array<float> centres = {};
		array<int> cells = {};
		array<float> levels = {};
		foreach (MS_TeamRacer racer : racers)
		{
			Vehicle ship = racer.GetVehicle();
			if (!ship) continue;
			CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(ship.FindComponent(CBM_FloodingComponent));
			if (!flooding || !flooding.IsReady()) continue;
			keys.Insert(racer.m_sTeam);
			int state = flooding.GetCompartmentCount();
			VehicleControllerComponent controller = VehicleControllerComponent.Cast(ship.FindComponent(VehicleControllerComponent));
			if (controller && controller.IsEngineOn()) state |= ENGINE_ON;
			ships.Insert(state);
			for (int compartment = 0; compartment < flooding.GetCompartmentCount(); compartment++)
			{
				vector centre = flooding.GetCompartmentVolume(compartment).GetOffset();
				centres.Insert(centre[0]);
				centres.Insert(centre[2]);
				float level = flooding.GetFlooding(compartment);
				int damage = Math.Round(flooding.GetDamage(compartment) * 100);
				int water = Math.Round(level * 100);
				int cell = damage + (water << 8);
				if (flooding.IsEngineCompartment(compartment)) cell |= ENGINE_ROOM;
				// The level at the last pass tells which way water enough to show is moving.
				int last = levels.Count();
				if (water > 0 && last < m_aLevels.Count() && level > m_aLevels[last]) cell |= RISING;
				if (water > 0 && last < m_aLevels.Count() && level < m_aLevels[last]) cell |= DRAINING;
				levels.Insert(level);
				cells.Insert(cell);
			}
		}
		m_aLevels = levels;
		bool same = sequence == m_iSequence && ships.Count() == m_aShips.Count() && cells.Count() == m_aCells.Count();
		for (int listed = 0; same && listed < ships.Count(); listed++)
			same = ships[listed] == m_aShips[listed];
		for (int index = 0; same && index < cells.Count(); index++)
			same = cells[index] == m_aCells[index];
		if (same) return;
		m_iSequence = sequence;
		m_aTeams.Copy(keys);
		m_aShips.Copy(ships);
		m_aCentres.Copy(centres);
		m_aCells.Copy(cells);
		m_iRevision++;
		Replication.BumpMe();
		OnStatusChanged();
	}

	protected void OnStatusChanged() { m_bChanged = true; }

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!System.IsConsoleApp()) GetGame().GetCallqueue().CallLater(UpdateHUD, 250, true);
	}

	protected void UpdateHUD()
	{
		AL_TeamScoreComponent score = AL_TeamScoreComponent.Cast(GetOwner().FindComponent(AL_TeamScoreComponent));
		SizeLayoutWidget card;
		if (score) card = score.GetMatchCard();
		bool show;
		if (card && !m_aTeams.IsEmpty() && m_iSequence == score.GetMatchSequence())
			show = score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE || score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		if (m_wRoot) m_wRoot.SetVisible(show);
		if (!show || (!m_wRoot && !CreateHUD(card.GetParent()))) return;
		float scale = GetGame().GetWorkspace().DPIScale(1);
		int metadata = score.GetTeamDisplayMetadataRevision();
		if (!m_bChanged && scale == m_fDrawnScale && metadata == m_iDrawnMetadata) return;
		m_fDrawnScale = scale;
		m_iDrawnMetadata = metadata;
		// Ships follow the round's team order: the first sits left of the standings line, the second right of it.
		array<ref MS_ScoreboardRow> rows = {};
		score.BuildScoreboardRows(rows);
		array<int> ships = {};
		array<int> colors = {};
		foreach (MS_ScoreboardRow row : rows)
		{
			foreach (int ship, string team : m_aTeams)
			{
				if (team != row.m_sTeamKey) continue;
				ships.Insert(ship);
				colors.Insert(row.m_iPackedColor);
			}
		}
		// A team's colour can arrive after its ship.
		m_bChanged = ships.Count() < m_aTeams.Count();
		foreach (int slot, SizeLayoutWidget size : m_aSlots)
		{
			bool used = slot < ships.Count();
			size.SetVisible(used);
			if (used) DrawShip(slot, ships[slot], colors[slot], scale);
		}
	}

	protected bool CreateHUD(Widget parent)
	{
		if (m_bLayoutFailed) return false;
		m_aSlots.Clear();
		m_aCanvases.Clear();
		m_aCommands.Clear();
		m_wRoot = GetGame().GetWorkspace().CreateWidgets(m_rLayout, parent);
		if (m_wRoot)
		{
			for (int slot = 0; slot < SLOTS; slot++)
			{
				SizeLayoutWidget size = SizeLayoutWidget.Cast(m_wRoot.FindAnyWidget(string.Format("Ship%1", slot)));
				CanvasWidget canvas = CanvasWidget.Cast(m_wRoot.FindAnyWidget(string.Format("ShipShape%1", slot)));
				if (!size || !canvas) break;
				m_aSlots.Insert(size);
				m_aCanvases.Insert(canvas);
				m_aCommands.Insert(null);
			}
		}
		if (!m_wRoot || m_aSlots.Count() != SLOTS)
		{
			m_bLayoutFailed = true;
			if (m_wRoot) m_wRoot.RemoveFromHierarchy();
			m_wRoot = null;
			PrintFormat("MS_UI event=ship_status_failed layout=%1", m_rLayout, level: LogLevel.ERROR);
			return false;
		}
		FrameSlot.SetAnchorMin(m_wRoot, 0, 0);
		FrameSlot.SetAnchorMax(m_wRoot, 1, 1);
		FrameSlot.SetOffsets(m_wRoot, 0, 0, 0, 0);
		m_bChanged = true;
		return true;
	}

	protected void DrawShip(int slot, int ship, int teamColor, float scale)
	{
		int first;
		for (int before = 0; before < ship; before++)
			first += m_aShips[before] & 255;
		int end = first + (m_aShips[ship] & 255);
		array<ref CanvasWidgetCommand> commands = {};
		array<float> hull = {};
		for (int point = 0; point < HULL.Count(); point += 2)
		{
			hull.Insert(HULL[point]);
			hull.Insert(HULL[point + 1]);
		}
		for (int mirrored = HULL.Count() - 4; mirrored >= 0; mirrored -= 2)
		{
			hull.Insert(HULL[mirrored]);
			hull.Insert(HEIGHT - HULL[mirrored + 1]);
		}
		Add(commands, teamColor, false, hull);
		// The propeller on its shaft is lit while the engine runs.
		int propeller = TANK;
		if (m_aShips[ship] & ENGINE_ON) propeller = INTACT.PackToInt();
		float middle = HEIGHT * 0.5;
		array<float> upperBlade = {5, middle - 1.5, 2.8, middle - 6, 3.6, middle - 11, 6.4, middle - 11, 7.2, middle - 6};
		array<float> lowerBlade = {5, middle + 1.5, 7.2, middle + 6, 6.4, middle + 11, 3.6, middle + 11, 2.8, middle + 6};
		Add(commands, propeller, false, upperBlade);
		Add(commands, propeller, false, lowerBlade);
		Add(commands, propeller, false, Band(3.5, 9.5, middle - 1.5, middle + 1.5));
		// Hull compartments stand in equal columns between the engine rooms and the bow.
		array<int> columns = {};
		array<int> engines = {};
		for (int cell = first; cell < end; cell++)
		{
			if (m_aCells[cell] & ENGINE_ROOM)
			{
				engines.Insert(cell);
				continue;
			}
			int along = Math.Round(m_aCentres[cell * 2 + 1]);
			if (!columns.Contains(along)) columns.Insert(along);
		}
		columns.Sort();
		float left = ENGINE_LEFT + ENGINE_WIDTH + GAP;
		float cellWidth = (HULL[8] - left - GAP * columns.Count()) / Math.Max(columns.Count(), 1);
		for (int tank = first; tank < end; tank++)
		{
			if (engines.Contains(tank)) continue;
			int tankAlong = Math.Round(m_aCentres[tank * 2 + 1]);
			float across = m_aCentres[tank * 2];
			float cellLeft = left + columns.Find(tankAlong) * (cellWidth + GAP);
			// Port compartments take the upper row and starboard ones the lower; one on the centreline spans both.
			float outer = PAD;
			float inner = middle - GAP * 0.5;
			if (across > 0.5)
			{
				outer = HEIGHT - PAD;
				inner = middle + GAP * 0.5;
			}
			else if (across > -0.5) inner = HEIGHT - PAD;
			DrawCell(commands, teamColor, false, outer, inner, cellLeft, cellLeft + cellWidth, m_aCells[tank]);
		}
		// Engine rooms share the block beside the propeller, plated on its stern side.
		float engineHeight = ENGINE_HEIGHT / Math.Max(engines.Count(), 1);
		foreach (int index, int engine : engines)
		{
			float top = middle - ENGINE_HEIGHT * 0.5 + index * engineHeight;
			float bottom = top + engineHeight;
			if (index < engines.Count() - 1) bottom -= GAP;
			DrawCell(commands, teamColor, true, ENGINE_LEFT, ENGINE_LEFT + ENGINE_WIDTH, top, bottom, m_aCells[engine]);
		}
		float unit = scale * m_aSlots[slot].GetHeightOverride() / HEIGHT;
		foreach (CanvasWidgetCommand command : commands)
		{
			array<float> vertices = PolygonDrawCommand.Cast(command).m_Vertices;
			foreach (int vertex, float value : vertices)
				vertices[vertex] = value * unit;
		}
		m_aCommands[slot] = commands;
		m_aCanvases[slot].SetDrawCommands(commands);
	}

	// One compartment from its plated edge (outer) to the opposite one (inner). The plating opens a breach as
	// wide as the damage, and the water that came in through it fills the tank behind.
	protected void DrawCell(array<ref CanvasWidgetCommand> commands, int hull, bool sternward, float outer, float inner, float from, float to, int state)
	{
		int damage = state & 255;
		int water = (state >> 8) & 255;
		float inboard = 1;
		if (inner < outer) inboard = -1;
		float plating = outer + inboard * STRIP;
		float centre = (from + to) * 0.5;
		Add(commands, TANK, sternward, Band(from, to, outer, inner));
		float breach;
		// Even a small breach stays visible.
		if (damage > 0) breach = Math.Max((to - from) * 0.005 * damage, 1);
		if (water > 0)
		{
			float level = plating + (inner - plating) * 0.01 * water;
			float lead = Math.Clamp(level + inboard * FRONT, Math.Min(plating, inner), Math.Max(plating, inner));
			float trail = Math.Clamp(level - inboard * FRONT, Math.Min(plating, inner), Math.Max(plating, inner));
			if (state & RISING)
			{
				array<float> pointed = {from, plating, to, plating, to, trail, centre, lead, from, trail};
				Add(commands, WATER.PackToInt(), sternward, pointed);
			}
			else if (state & DRAINING)
			{
				// The notch is cut back to the empty tank's colour: the hull under the tank's shade.
				Add(commands, WATER.PackToInt(), sternward, Band(from, to, plating, lead));
				array<float> notch = {from, lead, centre, trail, to, lead};
				Add(commands, hull, sternward, notch);
				Add(commands, TANK, sternward, notch);
			}
			else Add(commands, WATER.PackToInt(), sternward, Band(from, to, plating, level));
			if (damage > 0) Add(commands, WATER.PackToInt(), sternward, Band(centre - breach, centre + breach, outer, plating));
		}
		if (centre - breach <= from) return;
		Add(commands, INTACT.PackToInt(), sternward, Band(from, centre - breach, outer, plating));
		Add(commands, INTACT.PackToInt(), sternward, Band(centre + breach, to, outer, plating));
	}

	// A box along a compartment's plated edge, between two depths behind it.
	protected array<float> Band(float from, float to, float depth, float otherDepth)
	{
		array<float> band = {from, depth, to, depth, to, otherDepth, from, otherDepth};
		return band;
	}

	// Shapes are given along a compartment's plated edge and across it. An engine room's plated edge faces the stern.
	protected void Add(array<ref CanvasWidgetCommand> commands, int color, bool sternward, array<float> shape)
	{
		int count = shape.Count();
		float area;
		for (int corner = 0; corner < count; corner += 2)
		{
			int next = (corner + 2) % count;
			area += shape[corner] * shape[next + 1] - shape[next] * shape[corner + 1];
		}
		// The canvas drops some shapes wound anticlockwise. Turning a shape to face the stern reverses its winding.
		bool reverse = (area < 0) != sternward;
		array<float> vertices = {};
		for (int index = 0; index < count; index += 2)
		{
			int source = index;
			if (reverse) source = count - 2 - index;
			if (sternward)
			{
				vertices.Insert(shape[source + 1]);
				vertices.Insert(shape[source]);
				continue;
			}
			vertices.Insert(shape[source]);
			vertices.Insert(shape[source + 1]);
		}
		PolygonDrawCommand polygon = new PolygonDrawCommand();
		polygon.m_iColor = color;
		polygon.m_Vertices = vertices;
		commands.Insert(polygon);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdateHUD);
		super.OnDelete(owner);
	}
}

// The race knows each team's vehicle; only this add-on knows how to read a ship's compartments.
modded class MS_TeamRaceRules
{
	override protected void Poll(float now, float deadline)
	{
		super.Poll(now, deadline);
		MS_ShipStatusComponent status = MS_ShipStatusComponent.Cast(m_Score.GetOwner().FindComponent(MS_ShipStatusComponent));
		if (status) status.Publish(m_Score.GetMatchSequence(), m_aRacers, now);
	}
}
