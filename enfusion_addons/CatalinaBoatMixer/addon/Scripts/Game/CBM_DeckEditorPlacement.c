//! Native GM placement and movement assume every world has a terrain entity.
modded class SCR_Global
{
	override static bool IsPositionWithinTerrainBounds(vector pos, float errorMargin = 0.01)
	{
		GenericWorldEntity world = GetGame().GetWorldEntity();
		if (!world || world.GetTerrain(0, 0))
			return super.IsPositionWithinTerrainBounds(pos, errorMargin);

		// Ocean fixtures use their authored world bounds in place of terrain bounds.
		vector mins, maxs;
		BaseWorld scene = GetGame().GetWorld();
		scene.GetBoundBox(mins, maxs);
		if (pos[0] < (mins[0] - errorMargin) || pos[0] > (maxs[0] + errorMargin) || pos[2] < (mins[2] - errorMargin) || pos[2] > (maxs[2] + errorMargin))
			return false;

		float surfaceY = scene.GetSurfaceY(pos[0], pos[2]);
		return pos[1] > surfaceY || float.AlmostEqual(pos[1], surfaceY, errorMargin);
	}

	// Native TeleportLocalPlayer calls the native TeleportPlayer below; the debug camera uses it.
	override static bool TeleportLocalPlayer(vector worldPosition, SCR_EPlayerTeleportedReason teleportReason = SCR_EPlayerTeleportedReason.DEFAULT)
	{
		return TeleportPlayer(SCR_PlayerController.GetLocalPlayerId(), worldPosition, teleportReason);
	}

	// Native TeleportPlayer calls its own static bounds implementation internally.
	// Route ocean/deck teleports here so that path also receives the terrain-free check.
	override static bool TeleportPlayer(int playerId, vector worldPosition, SCR_EPlayerTeleportedReason teleportReason = SCR_EPlayerTeleportedReason.DEFAULT)
	{
		GenericWorldEntity world = GetGame().GetWorldEntity();
		vector point, normal;
		CBM_DeckColliderComponent nearby = CBM_DeckPlacement.SurfaceUnder(GetGame().GetWorld(), worldPosition, point, normal);
		if (!nearby && (!world || world.GetTerrain(0, 0)))
			return super.TeleportPlayer(playerId, worldPosition, teleportReason);
		if (!SCR_Global.IsPositionWithinTerrainBounds(worldPosition))
			return false;
		IEntity player = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		if (!player)
			return false;
		IEntity body = player;
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(player.FindComponent(SCR_CompartmentAccessComponent));
		if (access && access.GetVehicle())
			body = access.GetVehicle();
		vector pose[4], mins, maxs;
		body.GetWorldTransform(pose);
		pose[3] = worldPosition;
		CBM_DeckColliderComponent deck;
		if (nearby && CBM_DeckPlacement.IsPlaceable(body))
		{
			CBM_DeckPlacement.Bounds(body, mins, maxs);
			pose[3] = point - normal * mins[1];
			bool character = ChimeraCharacter.Cast(body) != null;
			deck = CBM_DeckPlacement.Resolve(body.GetWorld(), pose, mins, maxs, character, 1, body);
			// The deck under a cursor that rested on a vehicle is occupied.
			if (!deck)
				deck = CBM_DeckPlacement.ResolveNear(body.GetWorld(), pose, mins, maxs, character, body);
			if (!deck)
				return false;
		}
		else if (!ChimeraCharacter.Cast(body))
			SCR_TerrainHelper.OrientToTerrain(pose);
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		if (controller)
		{
			SCR_PlayerTeleportedFeedbackComponent feedback = SCR_PlayerTeleportedFeedbackComponent.Cast(controller.FindComponent(SCR_PlayerTeleportedFeedbackComponent));
			if (feedback) feedback.PlayerTeleported(player, false, teleportReason);
		}
		vector startingPosition = player.GetOrigin();
		BaseGameEntity entity = BaseGameEntity.Cast(body);
		if (entity) entity.Teleport(pose);
		else body.SetWorldTransform(pose);
		if (body.GetPhysics())
		{
			body.GetPhysics().SetVelocity(vector.Zero);
			body.GetPhysics().SetAngularVelocity(vector.Zero);
		}
		if (deck) CBM_DeckPlacement.Handoff(body, deck, pose[3]);
#ifdef ENABLE_DIAG
#ifndef WORKBENCH
		if (teleportReason == SCR_EPlayerTeleportedReason.DEFAULT && Replication.IsRunning())
			SCR_NotificationsComponent.SendToEveryone(ENotification.PLAYER_TELEPORTED_SELF, SCR_PlayerController.GetLocalPlayerId(), vector.Distance(startingPosition, player.GetOrigin()) * 100);
#endif
#endif
		return true;
	}
}

modded class SCR_PreviewEntityEditorUIComponent
{
	override protected bool GetPreviewPosAboveGeometry(vector cameraPos, vector cursorDir, out vector worldPos, out EEditorTransformVertical verticalMode)
	{
		if (!super.GetPreviewPosAboveGeometry(cameraPos, cursorDir, worldPos, verticalMode))
			return false;
		if (verticalMode == EEditorTransformVertical.GEOMETRY)
			m_PreviewEntityManager.CBM_SnapCursorToDeck(worldPos);
		return true;
	}
}

//! The context-menu teleport uses its own RPC instead of the drag-preview packet.
modded class SCR_PlayersManagerEditorComponent
{
	override void TeleportPlayerToPosition(vector position)
	{
		SCR_StatesEditorComponent states = SCR_StatesEditorComponent.Cast(SCR_StatesEditorComponent.GetInstance(SCR_StatesEditorComponent));
		if (states && states.GetState() != EEditorState.SELECTING)
			return;
		vector point, normal;
		CBM_DeckColliderComponent deck = CBM_DeckPlacement.SurfaceUnder(GetGame().GetWorld(), position, point, normal);
		if (!deck)
		{
			super.TeleportPlayerToPosition(position);
			return;
		}
		RplComponent node = RplComponent.Cast(deck.GetOwner().FindComponent(RplComponent));
		if (node)
			Rpc(CBM_TeleportPlayerOnDeckServer, node.Id(), deck.GetOwner().CoordToLocal(point));
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_TeleportPlayerOnDeckServer(RplId shipId, vector localPosition)
	{
		SCR_EditorManagerEntity manager = GetManager();
		if (!manager || !manager.IsOpened())
			return;
		RplComponent node = RplComponent.Cast(Replication.FindItem(shipId));
		if (!node || !node.GetEntity())
			return;
		IEntity ship = node.GetEntity();
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(ship.FindComponent(CBM_DeckColliderComponent));
		if (!deck || !deck.AllowsPlacement())
			return;
		vector position = ship.CoordToParent(localPosition);
		vector point, normal;
		if (!SCR_Global.IsPositionWithinTerrainBounds(position) || CBM_DeckPlacement.Surface(ship.GetWorld(), position, 1, point, normal) != deck)
			return;
		IEntity player = SCR_PossessingManagerComponent.GetPlayerMainEntity(manager.GetPlayerID());
		if (!player)
			return;
		if (player.GetRootParent() != player)
		{
			// Native seated-player teleports move the occupied vehicle on the server.
			TeleportPlayerToPositionServer(player, manager.GetPlayerID(), point);
			return;
		}
		if (CBM_DeckPlacement.IsPlaceable(player))
			Rpc(CBM_TeleportPlayerOnDeckOwner, manager.GetPlayerID(), shipId, ship.CoordToLocal(point));
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void CBM_TeleportPlayerOnDeckOwner(int playerId, RplId shipId, vector localPosition)
	{
		RplComponent node = RplComponent.Cast(Replication.FindItem(shipId));
		if (!node || !node.GetEntity())
			return;
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(node.GetEntity().FindComponent(CBM_DeckColliderComponent));
		if (!deck || !deck.AllowsPlacement())
			return;
		SCR_Global.TeleportPlayer(playerId, node.GetEntity().CoordToParent(localPosition));
	}
}

//! Keep GM deck previews separate from the native "put into vehicle" interaction.
modded class SCR_PreviewEntityEditorComponent
{
	protected CBM_DeckColliderComponent m_CBMPreviewDeck;
	protected bool m_bCBMPlacementBlocked;

	CBM_DeckColliderComponent CBM_PreviewDeck() { return m_CBMPreviewDeck; }
	bool CBM_PlacementBlocked() { return m_bCBMPlacementBlocked; }

	void CBM_SnapCursorToDeck(inout vector position)
	{
		if (!m_PreviewEntity || !CBM_IsDeckObject() || IsMovingVertically())
			return;
		// The native cursor ray adds the old height above terrain (ASL in ocean worlds).
		// Identify the floor at the actual cursor hit before applying the entity's bounds.
		vector cursor = position - vector.Up * GetPreviewHeightAboveTerrain();
		vector point, normal, mins, maxs;
		if (!CBM_DeckPlacement.Surface(m_PreviewEntity.GetWorld(), cursor, 0.3, point, normal))
			return;
		m_PreviewEntity.GetPreviewBounds(mins, maxs);
		mins[1] = Math.Min(mins[1], 0);
		position = point - normal * mins[1];
	}

	protected bool CBM_IsDeckObject()
	{
		return m_EntityType == EEditableEntityType.CHARACTER || m_EntityType == EEditableEntityType.VEHICLE;
	}

	override protected bool CanInteractWith(SCR_EditableEntityComponent target, out bool snap, out EEditableEntityInteraction interaction, bool isDelegate)
	{
		if (CBM_IsDeckObject() && target && target.GetOwner())
		{
			CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(target.GetOwner().GetRootParent().FindComponent(CBM_DeckColliderComponent));
			if (deck && deck.AllowsPlacement())
				return false;
		}
		return super.CanInteractWith(target, snap, interaction, isDelegate);
	}

	override void SetPreviewTransform(vector transform[4], float timeSlice = 1, bool instant = false, EEditorTransformVertical verticalMode = EEditorTransformVertical.TERRAIN)
	{
		m_CBMPreviewDeck = null;
		if (m_bCBMPlacementBlocked)
			ShowAsDisabled(false);
		m_bCBMPlacementBlocked = false;
		if (m_PreviewEntity && CBM_IsDeckObject() && verticalMode == EEditorTransformVertical.GEOMETRY && !IsMovingVertically())
		{
			vector pose[4], mins, maxs;
			Math3D.MatrixCopy(transform, pose);
			m_PreviewEntity.GetPreviewBounds(mins, maxs);
			mins[1] = Math.Min(mins[1], 0);
			vector point, normal;
			CBM_DeckColliderComponent nearby = CBM_DeckPlacement.Surface(m_PreviewEntity.GetWorld(), pose[3] + pose[1] * mins[1], 1, point, normal);
			m_CBMPreviewDeck = CBM_DeckPlacement.Resolve(m_PreviewEntity.GetWorld(), pose, mins, maxs, m_EntityType == EEditableEntityType.CHARACTER, 1, null, m_PreviewEntity.GetExcludeArray());
			if (nearby)
			{
				// SEA preserves the resolved height instead of tracing through a lower floor again.
				super.SetPreviewTransform(pose, timeSlice, true, EEditorTransformVertical.SEA);
				m_bCBMPlacementBlocked = !m_CBMPreviewDeck;
				if (m_bCBMPlacementBlocked)
					ShowAsDisabled(true);
				return;
			}
		}
		super.SetPreviewTransform(transform, timeSlice, instant, verticalMode);
	}
}

//! Extend the native placement packet with a ship identity and a ship-relative pose.
//! Native parent/target fields retain their normal layer/seat meanings.
modded class SCR_EditorPreviewParams
{
	RplId m_CBMDeckId = RplId.Invalid();
	vector m_CBMDeckLocal[4];

	CBM_DeckColliderComponent CBM_GetDeck()
	{
		RplComponent node = RplComponent.Cast(Replication.FindItem(m_CBMDeckId));
		if (!node || !node.GetEntity())
			return null;
		return CBM_DeckColliderComponent.Cast(node.GetEntity().FindComponent(CBM_DeckColliderComponent));
	}

	override static SCR_EditorPreviewParams CreateParamsFromPreview(SCR_PreviewEntityEditorComponent previewManager, SCR_EditableEntityComponent parent = null, bool parentChanged = false)
	{
		if (previewManager.CBM_PlacementBlocked())
		{
			SCR_NotificationsComponent.SendLocal(ENotification.EDITOR_TRANSFORMING_INCORRECT_POSITION);
			return null;
		}
		SCR_EditorPreviewParams params = super.CreateParamsFromPreview(previewManager, parent, parentChanged);
		CBM_DeckColliderComponent deck = previewManager.CBM_PreviewDeck();
		if (params && deck)
		{
			RplComponent node = RplComponent.Cast(deck.GetOwner().FindComponent(RplComponent));
			if (!node)
				return null;
			params.m_CBMDeckId = node.Id();
			vector ship[4];
			deck.GetOwner().GetWorldTransform(ship);
			Math3D.MatrixInvMultiply4(ship, params.m_vTransform, params.m_CBMDeckLocal);
		}
		return params;
	}

	override void GetWorldTransform(out vector outTransform[4])
	{
		if (!m_CBMDeckId.IsValid())
		{
			super.GetWorldTransform(outTransform);
			return;
		}
		CBM_DeckColliderComponent deck = CBM_GetDeck();
		if (!deck)
		{
			super.GetWorldTransform(outTransform);
			return;
		}
		vector ship[4];
		deck.GetOwner().GetWorldTransform(ship);
		Math3D.MatrixMultiply4(ship, m_CBMDeckLocal, outTransform);
		outTransform[3] = m_Offset.Multiply4(outTransform);
	}

	override bool Deserialize()
	{
		if (!super.Deserialize())
			return false;
		CBM_DeckColliderComponent deck = CBM_GetDeck();
		return !m_CBMDeckId.IsValid() || (deck && deck.AllowsPlacement());
	}

	override static void Encode(SSnapSerializerBase snapshot, ScriptCtx hint, ScriptBitSerializer packet)
	{
		snapshot.Serialize(packet, 140);
	}

	override static bool Decode(ScriptBitSerializer packet, ScriptCtx hint, SSnapSerializerBase snapshot)
	{
		return snapshot.Serialize(packet, 140);
	}

	override static bool SnapCompare(SSnapSerializerBase lhs, SSnapSerializerBase rhs, ScriptCtx hint)
	{
		return lhs.CompareSnapshots(rhs, 140);
	}

	override static bool PropCompare(SCR_EditorPreviewParams prop, SSnapSerializerBase snapshot, ScriptCtx hint)
	{
		return super.PropCompare(prop, snapshot, hint) && snapshot.Compare(prop.m_CBMDeckId, 4) && snapshot.Compare(prop.m_CBMDeckLocal, 48);
	}

	override static bool Extract(SCR_EditorPreviewParams prop, ScriptCtx hint, SSnapSerializerBase snapshot)
	{
		if (!super.Extract(prop, hint, snapshot))
			return false;
		snapshot.SerializeBytes(prop.m_CBMDeckId, 4);
		snapshot.SerializeBytes(prop.m_CBMDeckLocal, 48);
		return true;
	}

	override static bool Inject(SSnapSerializerBase snapshot, ScriptCtx hint, SCR_EditorPreviewParams prop)
	{
		if (!super.Inject(snapshot, hint, prop))
			return false;
		snapshot.SerializeBytes(prop.m_CBMDeckId, 4);
		snapshot.SerializeBytes(prop.m_CBMDeckLocal, 48);
		return true;
	}
}

modded class SCR_RefPreviewEntity
{
	static CBM_DeckColliderComponent s_CBMCommitDeck;

	override void ApplyReference(SCR_EditorPreviewParams param)
	{
		CBM_DeckColliderComponent previous = s_CBMCommitDeck;
		s_CBMCommitDeck = param.CBM_GetDeck();
		super.ApplyReference(param);
		s_CBMCommitDeck = previous;
	}
}

modded class SCR_EditableEntityComponent
{
	override bool SetTransform(vector transform[4], bool changedByUser = false)
	{
		CBM_DeckColliderComponent deck = SCR_RefPreviewEntity.s_CBMCommitDeck;
		if (!deck || !CBM_DeckPlacement.IsPlaceable(GetOwner()))
			return super.SetTransform(transform, changedByUser);

		vector pose[4], mins, maxs;
		Math3D.MatrixCopy(transform, pose);
		CBM_DeckPlacement.Bounds(GetOwner(), mins, maxs);
		if (CBM_DeckPlacement.Resolve(GetOwner().GetWorld(), pose, mins, maxs, ChimeraCharacter.Cast(GetOwner()) != null, 1, GetOwner()) != deck)
			return false;
		if (!super.SetTransform(pose, changedByUser))
			return false;
		RplComponent node = RplComponent.Cast(deck.GetOwner().FindComponent(RplComponent));
		if (!node)
			return false;
		vector ship[4], local[4];
		deck.GetOwner().GetWorldTransform(ship);
		Math3D.MatrixInvMultiply4(ship, pose, local);
		// Follow native teleport on the same reliable channel, but resolve the ship at receipt.
		CBM_PlaceOnDeckOwner(node.Id(), local);
		if (CanRpc())
			Rpc(CBM_PlaceOnDeckOwner, node.Id(), local);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void CBM_PlaceOnDeckOwner(RplId shipId, vector local[4])
	{
		RplComponent own = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (own && own.IsProxy() && !own.IsOwnerProxy())
			return;
		if (own && ChimeraCharacter.Cast(GetOwner()) && !own.IsOwner())
			return;
		RplComponent node = RplComponent.Cast(Replication.FindItem(shipId));
		if (!node || !node.GetEntity())
			return;
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(node.GetEntity().FindComponent(CBM_DeckColliderComponent));
		if (!deck || !deck.AllowsPlacement())
			return;
		vector ship[4], pose[4];
		node.GetEntity().GetWorldTransform(ship);
		Math3D.MatrixMultiply4(ship, local, pose);
		BaseGameEntity body = BaseGameEntity.Cast(GetOwner());
		if (!body)
			return;
		body.Teleport(pose);
		CBM_DeckPlacement.Handoff(body, deck, pose[3]);
	}
}
