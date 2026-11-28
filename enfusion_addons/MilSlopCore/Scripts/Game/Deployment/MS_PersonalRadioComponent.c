class MS_PersonalRadioPlayer
{
	string m_sIdentity;
	ScriptedInventoryStorageManagerComponent m_Inventory;
	int m_iFrequency;
	protected IEntity m_Radio;
	protected MS_PersonalRadioAssignments m_Assignments;

	void MS_PersonalRadioPlayer(MS_PersonalRadioAssignments assignments)
	{
		m_Assignments = assignments;
	}

	void Bind(ScriptedInventoryStorageManagerComponent inventory)
	{
		if (m_Inventory == inventory)
			return;
		Release();
		m_Inventory = inventory;
		if (inventory)
		{
			inventory.m_OnItemAddedInvoker.Insert(OnInventoryChanged);
			inventory.m_OnItemRemovedInvoker.Insert(OnInventoryChanged);
		}
	}

	void Release()
	{
		if (m_Inventory)
		{
			m_Inventory.m_OnItemAddedInvoker.Remove(OnInventoryChanged);
			m_Inventory.m_OnItemRemovedInvoker.Remove(OnInventoryChanged);
		}
		GetGame().GetCallqueue().Remove(Refresh);
		m_Inventory = null;
		m_iFrequency = 0;
		DeleteRadio();
	}

	protected void DeleteRadio()
	{
		if (m_Radio && !m_Radio.IsDeleted())
			RplComponent.DeleteRplEntity(m_Radio, false);
		m_Radio = null;
	}

	protected void OnInventoryChanged(IEntity item, BaseInventoryStorageComponent storage)
	{
		if (item && ((!m_Radio && m_iFrequency) || item == m_Radio
			|| item.FindComponent(SCR_RadioComponent) || item.FindComponent(BaseInventoryStorageComponent)))
			ScheduleRefresh(0);
	}

	protected void ScheduleRefresh(int delay)
	{
		ScriptCallQueue queue = GetGame().GetCallqueue();
		if (queue.GetRemainingTime(Refresh) < 0)
			queue.CallLater(Refresh, delay);
	}

	void Refresh()
	{
		GetGame().GetCallqueue().Remove(Refresh);
		if (!m_Inventory || !MS_DisconnectStandIns.IsAlive(m_Inventory.GetOwner()))
			return;

		if (m_Radio && (m_Radio.IsDeleted() || !m_Inventory.Contains(m_Radio)))
			DeleteRadio();
		array<IEntity> radios = {};
		m_Inventory.FindItemsWithComponents(radios, {SCR_RadioComponent, BaseRadioComponent}, EStoragePurpose.PURPOSE_ANY);
		foreach (IEntity radio : radios)
		{
			if (!radio || radio == m_Radio || radio.IsDeleted())
				continue;
			// A radio backpack can contain other equipment. Drop it intact.
			InventoryStorageSlot slot = InventoryItemComponent.Cast(radio.FindComponent(InventoryItemComponent)).GetParentSlot();
			if (slot && m_Inventory.TryRemoveItemFromStorage(radio, slot.GetStorage()))
				BaseRadioComponent.Cast(radio.FindComponent(BaseRadioComponent)).SetPower(false);
		}

		if (!m_iFrequency)
			return;
		if (m_Radio)
		{
			Tune(m_Radio);
			return;
		}
		if (!m_Inventory.CanInsertResource(MS_PersonalRadioComponent.RADIO_PREFAB, EStoragePurpose.PURPOSE_DEPOSIT))
			return;
		IEntity item = GetGame().SpawnEntityPrefab(Resource.Load(MS_PersonalRadioComponent.RADIO_PREFAB), m_Inventory.GetOwner().GetWorld());
		if (!item)
			return;
		Tune(item);
		m_Radio = item;
		if (!m_Inventory.TryInsertItem(item, EStoragePurpose.PURPOSE_DEPOSIT))
		{
			DeleteRadio();
			ScheduleRefresh(1000);
		}
	}

	protected void Tune(IEntity item)
	{
		MS_PersonalRadioItemComponent.Cast(item.FindComponent(MS_PersonalRadioItemComponent)).Assign(m_Assignments, m_sIdentity, m_iFrequency);
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop")]
class MS_PersonalRadioComponentClass : SCR_BaseGameModeComponentClass {}

class MS_PersonalRadioComponent : SCR_BaseGameModeComponent
{
	static const ResourceName RADIO_PREFAB = "{D728C35EF6D1A940}Prefabs/Items/Equipment/Radios/MS_PersonalRadio.et";
	protected ref MS_PersonalRadioAssignments m_Assignments;
	protected ref map<int, ref MS_PersonalRadioPlayer> m_Players = new map<int, ref MS_PersonalRadioPlayer>();
	protected SL_TeamSelectionComponent m_Teams;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!Replication.IsServer())
			return;
		m_Teams = SL_TeamSelectionComponent.Cast(GetOwner().FindComponent(SL_TeamSelectionComponent));
		if (!m_Teams)
			return;
		m_Assignments = new MS_PersonalRadioAssignments();
		m_Assignments.Restore();
		m_Teams.GetOnConnectorIdentityChanged().Insert(OnIdentityChanged);
		m_Teams.GetOnConnectorUnregistered().Insert(OnUnregistered);
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int playerId : players)
		{
			int generation, revision;
			string identity;
			SL_ConnectorIdentityScope scope;
			if (m_Teams.TryGetConnectorIdentity(playerId, generation, revision, identity, scope))
				OnIdentityChanged(playerId, generation, revision, "", identity, SL_ConnectorIdentityScope.UNRESOLVED, scope);
		}
	}

	override void OnGameEnd()
	{
		if (m_Assignments)
		{
			m_Teams.GetOnConnectorIdentityChanged().Remove(OnIdentityChanged);
			m_Teams.GetOnConnectorUnregistered().Remove(OnUnregistered);
			int now = System.GetUnixTime();
			foreach (MS_PersonalRadioPlayer player : m_Players)
			{
				m_Assignments.Disconnect(player.m_sIdentity, now);
				player.Release();
			}
			m_Assignments.Save();
			m_Players.Clear();
			m_Assignments = null;
		}
		super.OnGameEnd();
	}

	protected MS_PersonalRadioPlayer Player(int playerId)
	{
		MS_PersonalRadioPlayer player = m_Players.Get(playerId);
		if (!player)
		{
			player = new MS_PersonalRadioPlayer(m_Assignments);
			m_Players.Set(playerId, player);
		}
		return player;
	}

	protected void OnIdentityChanged(int playerId, int generation, int revision, string previousIdentity,
		string identity, SL_ConnectorIdentityScope previousScope, SL_ConnectorIdentityScope scope)
	{
		m_Assignments.Connect(identity, previousIdentity);
		MS_PersonalRadioPlayer player = Player(playerId);
		player.m_sIdentity = identity;
		if (player.m_Inventory)
			Issue(player, true);
		if (!previousIdentity.IsEmpty())
			RetryPending();
	}

	protected void OnUnregistered(int playerId, int generation)
	{
		MS_PersonalRadioPlayer player = m_Players.Get(playerId);
		if (!player)
			return;
		m_Assignments.Disconnect(player.m_sIdentity, System.GetUnixTime());
		player.Release();
		m_Players.Remove(playerId);
		RetryPending();
	}

	override void OnPlayerKilled(notnull SCR_InstigatorContextData instigatorContextData)
	{
		super.OnPlayerKilled(instigatorContextData);
		MS_PersonalRadioPlayer player = m_Players.Get(instigatorContextData.GetVictimPlayerID());
		if (player && player.m_Inventory && player.m_Inventory.GetOwner() == instigatorContextData.GetVictimEntity())
			player.Release();
	}

	override bool PreparePlayerEntity_S(SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnHandlerComponent handlerComponent, SCR_SpawnData data, IEntity entity)
	{
		if (!super.PreparePlayerEntity_S(requestComponent, handlerComponent, data, entity))
			return false;
		if (!m_Assignments)
			return true;
		MS_PersonalRadioPlayer player = Player(requestComponent.GetPlayerId());
		MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
		if (deployment && deployment.UsesPersonalRadios() && MS_DisconnectStandIns.IsAlive(entity))
		{
			player.Bind(ScriptedInventoryStorageManagerComponent.Cast(entity.FindComponent(ScriptedInventoryStorageManagerComponent)));
			Issue(player, true);
		}
		else
			player.Release();
		return true;
	}

	protected bool Issue(MS_PersonalRadioPlayer player, bool refresh = false)
	{
		int frequency;
		if (!player.m_sIdentity.IsEmpty())
			frequency = m_Assignments.Assign(player.m_sIdentity);
		if (refresh || player.m_iFrequency != frequency)
		{
			player.m_iFrequency = frequency;
			player.Refresh();
		}
		return frequency != 0;
	}

	protected void RetryPending()
	{
		MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
		if (!deployment || !deployment.UsesPersonalRadios())
			return;
		foreach (MS_PersonalRadioPlayer player : m_Players)
		{
			if (!player.m_iFrequency && !player.m_sIdentity.IsEmpty() && player.m_Inventory
				&& MS_DisconnectStandIns.IsAlive(player.m_Inventory.GetOwner()) && !Issue(player))
				break;
		}
	}
}
