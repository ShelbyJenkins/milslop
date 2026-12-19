[ComponentEditorProps(category: "GameScripted/Mil Slop")]
class MS_FriendlyMapComponentClass : SCR_BaseGameModeComponentClass {}

class MS_FriendlyMapSnapshot
{
	ref array<IEntity> Entities = {};
	// Each contact uses two map coordinates followed by its icon kind.
	ref array<float> Contacts = {};
}

class MS_FriendlyMapComponent : SCR_BaseGameModeComponent
{
	protected static const ResourceName MARKER_LAYOUT = "{0CF9A6FB588EB475}UI/layouts/Map/MapMarkerSquadMember.layout";
	protected static const ResourceName MARKER_ICONS = "{2EFEA2AF1F38E7F0}UI/Textures/Icons/icons_wrapperUI-64.imageset";
	protected ref set<IEntity> m_Tracked = new set<IEntity>();
	protected ref array<float> m_Contacts = {};
	protected ref array<Widget> m_Widgets = {};
	protected Widget m_Frame;
	protected Widget m_OwnMarker;
	protected int m_MapVisit;
	protected int m_OwnIndex;
	protected string m_SnapshotFaction;
	protected WorldTimestamp m_SnapshotTime;

	protected static bool SharesPosition(Faction viewer, Faction target)
	{
		return viewer && target
			&& viewer.GetFactionKey() != MS_FactionConfiguratorEntity.MILSLOP_FACTION_KEY
			&& target.GetFactionKey() != MS_FactionConfiguratorEntity.MILSLOP_FACTION_KEY
			&& viewer.IsFactionFriendly(target) && target.IsFactionFriendly(viewer);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (Replication.IsServer())
		{
			GetGame().GetCallqueue().CallLater(TrackExisting, 1000);
			GetGame().GetCallqueue().CallLater(SendSnapshots, 1000, true);
		}
		if (!System.IsConsoleApp())
		{
			SCR_MapEntity.GetOnMapOpenComplete().Insert(OnMapOpened);
			SCR_MapEntity.GetOnMapClose().Insert(OnMapClosed);
		}
	}

	protected void TrackExisting()
	{
		BaseWorld world = GetGame().GetWorld();
		vector mins, maxs;
		world.GetBoundBox(mins, maxs);
		world.QueryEntitiesByAABB(mins, maxs, TrackExistingEntity, IsContact, EQueryEntitiesFlags.DYNAMIC);
	}

	protected bool IsContact(IEntity entity) { return ChimeraCharacter.Cast(entity) || BaseVehicle.Cast(entity); }

	protected bool TrackExistingEntity(IEntity entity)
	{
		m_Tracked.Insert(entity);
		return true;
	}

	override void OnControllableSpawned(IEntity entity)
	{
		if (Replication.IsServer() && IsContact(entity))
			m_Tracked.Insert(entity);
	}

	override void OnControllableDeleted(IEntity entity)
	{
		m_Tracked.RemoveItem(entity);
	}

	protected static bool IsLive(IEntity entity)
	{
		if (!entity)
			return false;
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (character)
			return character.GetCharacterController().GetLifeState() != ECharacterLifeState.DEAD;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(entity);
		return !damage || !damage.IsDestroyed();
	}

	protected MS_FriendlyMapSnapshot CollectContacts(Faction viewer, PlayerManager players)
	{
		MS_FriendlyMapSnapshot snapshot = new MS_FriendlyMapSnapshot();
		foreach (IEntity entity : m_Tracked)
		{
			if (!SharesPosition(viewer, SCR_AIFactionHandling.GetEntityPerceivedFaction(entity)) || !IsLive(entity))
				continue;
			int playerId = players.GetPlayerIdFromControlledEntity(entity);
			if (playerId > 0 && !SharesPosition(viewer, SCR_FactionManager.SGetPlayerFaction(playerId)))
				continue;
			vector position = entity.GetOrigin();
			snapshot.Entities.Insert(entity);
			snapshot.Contacts.Insert(position[0]);
			snapshot.Contacts.Insert(position[2]);
			snapshot.Contacts.Insert(BaseVehicle.Cast(entity) != null);
		}
		return snapshot;
	}

	protected void SendSnapshots()
	{
		PlayerManager players = GetGame().GetPlayerManager();
		array<int> ids = {};
		players.GetPlayers(ids);
		map<Faction, ref MS_FriendlyMapSnapshot> snapshots = new map<Faction, ref MS_FriendlyMapSnapshot>();
		foreach (int id : ids)
		{
			SCR_PlayerController controller = SCR_PlayerController.Cast(players.GetPlayerController(id));
			if (!controller || controller.MS_GetMapVisit() == 0)
				continue;
			Faction viewer = SCR_FactionManager.SGetPlayerFaction(id);
			IEntity own = controller.GetControlledEntity();
			if (!SharesPosition(viewer, viewer) || !IsLive(own) || SCR_FactionManager.SGetFaction(own) != viewer)
				continue;
			MS_FriendlyMapSnapshot snapshot = snapshots.Get(viewer);
			if (!snapshot)
			{
				snapshot = CollectContacts(viewer, players);
				snapshots.Insert(viewer, snapshot);
			}
			WorldTimestamp stamp = ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp();
			controller.MS_SendMapSnapshot(stamp, viewer.GetFactionKey(), snapshot.Entities.Find(own), snapshot.Contacts);
		}
	}

	protected void OnMapOpened(MapConfiguration config)
	{
		if (config.MapEntityMode != EMapEntityMode.FULLSCREEN)
			return;
		m_Frame = config.RootWidgetRef.FindAnyWidget(SCR_MapConstants.MAP_FRAME_NAME);
		if (!m_Frame)
			return;
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (controller)
			controller.MS_SetMapVisit(++m_MapVisit);
		UpdateMap();
		GetGame().GetCallqueue().CallLater(UpdateMap, 100, true);
	}

	protected void OnMapClosed(MapConfiguration config)
	{
		if (config.MapEntityMode == EMapEntityMode.FULLSCREEN)
			CloseMap();
	}

	protected void CloseMap()
	{
		if (GetGame())
		{
			if (m_MapVisit > 0)
			{
				SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
				if (controller)
					controller.MS_SetMapVisit(0);
			}
			GetGame().GetCallqueue().Remove(UpdateMap);
		}
		if (m_OwnMarker)
			m_OwnMarker.RemoveFromHierarchy();
		foreach (Widget marker : m_Widgets)
		{
			if (marker)
				marker.RemoveFromHierarchy();
		}
		m_Frame = null;
		m_OwnMarker = null;
		m_Widgets.Clear();
		m_Contacts.Clear();
	}

	void ReceiveSnapshot(int visit, WorldTimestamp stamp, string factionKey, int ownIndex, array<float> contacts)
	{
		if (!m_Frame || visit != m_MapVisit || stamp.Less(m_SnapshotTime))
			return;
		m_SnapshotTime = stamp;
		m_SnapshotFaction = factionKey;
		m_OwnIndex = ownIndex;
		m_Contacts.Copy(contacts);
	}

	protected void DrawMarker(Widget marker, float east, float north, int kind)
	{
		if (!marker)
			return;
		if (marker.GetUserID() != kind)
		{
			SCR_MapMarkerDynamicWComponent icon = SCR_MapMarkerDynamicWComponent.Cast(marker.FindHandler(SCR_MapMarkerDynamicWComponent));
			string image = "player";
			if (kind == 1)
				image = "vehicle";
			icon.SetImage(MARKER_ICONS, image);
			icon.SetColor(Color.FromRGBA(4, 139, 229, 255));
			icon.SetText("YOU");
			icon.SetTextVisible(kind == 2);
			marker.SetUserID(kind);
		}
		int x, y;
		SCR_MapEntity.GetMapInstance().WorldToScreen(east, north, x, y, true);
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		FrameSlot.SetPos(marker, workspace.DPIUnscale(x), workspace.DPIUnscale(y));
	}

	protected void UpdateMap()
	{
		if (!m_Frame)
		{
			CloseMap();
			return;
		}
		PlayerController controller = GetGame().GetPlayerController();
		IEntity own;
		if (controller)
			own = controller.GetControlledEntity();
		bool live = IsLive(own);
		if (live)
		{
			if (!m_OwnMarker)
				m_OwnMarker = GetGame().GetWorkspace().CreateWidgets(MARKER_LAYOUT, m_Frame);
			vector position = MP_VehicleCrew.GetCharacterPosition(own);
			DrawMarker(m_OwnMarker, position[0], position[2], 2);
		}
		if (m_OwnMarker)
			m_OwnMarker.SetVisible(live);

		Faction viewer = SCR_FactionManager.SGetLocalPlayerFaction();
		int used;
		WorldTimestamp now = ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp();
		if (live && SharesPosition(viewer, viewer) && viewer.GetFactionKey() == m_SnapshotFaction
			&& now.DiffSeconds(m_SnapshotTime) < 2.5)
		{
			for (int offset = 0; offset < m_Contacts.Count(); offset += 3)
			{
				if (offset / 3 == m_OwnIndex)
					continue;
				if (used == m_Widgets.Count())
				{
					Widget marker = GetGame().GetWorkspace().CreateWidgets(MARKER_LAYOUT, m_Frame);
					if (!marker)
						break;
					marker.SetUserID(-1);
					m_Widgets.Insert(marker);
				}
				m_Widgets[used].SetVisible(true);
				DrawMarker(m_Widgets[used++], m_Contacts[offset], m_Contacts[offset + 1], m_Contacts[offset + 2]);
			}
		}
		for (int index = used; index < m_Widgets.Count(); index++)
			m_Widgets[index].SetVisible(false);
	}

	protected void Stop()
	{
		SCR_MapEntity.GetOnMapOpenComplete().Remove(OnMapOpened);
		SCR_MapEntity.GetOnMapClose().Remove(OnMapClosed);
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TrackExisting);
			GetGame().GetCallqueue().Remove(SendSnapshots);
		}
		CloseMap();
		m_Tracked.Clear();
	}

	override void OnGameEnd()
	{
		Stop();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		Stop();
		super.OnDelete(owner);
	}
}

modded class SCR_PlayerController
{
	protected int m_MSMapVisit;

	int MS_GetMapVisit() { return m_MSMapVisit; }
	void MS_SetMapVisit(int visit) { Rpc(MS_RpcSetMapVisit, visit); }

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void MS_RpcSetMapVisit(int visit) { m_MSMapVisit = visit; }

	void MS_SendMapSnapshot(WorldTimestamp stamp, string factionKey, int ownIndex, array<float> contacts)
	{
		Rpc(MS_RpcMapSnapshot, m_MSMapVisit, stamp, factionKey, ownIndex, contacts);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void MS_RpcMapSnapshot(int visit, WorldTimestamp stamp, string factionKey, int ownIndex, array<float> contacts)
	{
		if (GetGame().GetPlayerController() != this || !GetGame().GetGameMode())
			return;
		MS_FriendlyMapComponent mapComponent = MS_FriendlyMapComponent.Cast(GetGame().GetGameMode().FindComponent(MS_FriendlyMapComponent));
		if (mapComponent)
			mapComponent.ReceiveSnapshot(visit, stamp, factionKey, ownIndex, contacts);
	}
}
