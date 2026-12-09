// CBM integration stays in the assembly that depends on both Mil Slop and CBM.
modded class MS_ArenaContentSource
{
	override protected void PrepareSpawnGroups(BaseWorld world)
	{
		super.PrepareSpawnGroups(world);
		foreach (int index, MS_ArenaContentSourceEntry entry : m_aEntries)
		{
			IEntity body = world.FindEntityByID(entry.m_SourceId);
			if (!body) continue;
			Physics physics = body.GetPhysics();
			bool cargo = !Vehicle.Cast(body) && !ChimeraCharacter.Cast(body) && physics
				&& physics.IsDynamic() && physics.GetMass() >= CBM_FlightDeckComponent.CARGO_MIN_MASS_KG;
			bool placeable = cargo || CBM_DeckPlacement.IsPlaceable(body, true);
			vector mins, maxs;
			CBM_DeckPlacement.Bounds(body, mins, maxs);
			float best = float.MAX;
			foreach (int carrier, MS_ArenaContentSourceEntry support : m_aEntries)
			{
				if (carrier == index) continue;
				IEntity ship = world.FindEntityByID(support.m_SourceId);
				CBM_DeckColliderComponent deck = null;
				if (ship) deck = CBM_DeckColliderComponent.Cast(ship.FindComponent(CBM_DeckColliderComponent));
				if (!deck || !deck.SnapsOnStart()) continue;
				// Captured children become independent roots. Their authored carrier
				// remains valid even while the original is physically parented.
				if (entry.m_sPath.StartsWith(support.m_sPath + "/"))
				{
					entry.m_iCarrier = carrier;
					break;
				}
				if (!placeable) continue;
				float distance = CBM_DeckPlacement.AuthoredSupport(deck, support.m_aTransform, entry.m_aTransform,
					mins, maxs, ChimeraCharacter.Cast(body) != null);
				if (distance < 0 || distance >= best) continue;
				best = distance;
				entry.m_iCarrier = carrier;
			}
		}
	}
}

modded class MS_ArenaContentBuild
{
	override protected void OnPlacementCreated(MS_ArenaPrefabPlacement placement, IEntity entity, bool logical)
	{
		super.OnPlacementCreated(placement, entity, logical);
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		CBM_HelmComponent helm = CBM_HelmComponent.Find(m_SpawnCarrier);
		if (character && helm) helm.Board(character);
	}
}
