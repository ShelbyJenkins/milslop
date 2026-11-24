[EntityEditorProps(category: "GameScripted/Nobody's Sea", description: "Hides one of the world's own rivers, for where another river has been laid over it.", color: "80 160 255 255")]
class NS_RiverMaskEntityClass : GenericEntityClass
{
#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	static override int _WB_GetAfterWorldUpdateSpecs(WorldEditorAPI api, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	//------------------------------------------------------------------------------------------------
	static override void _WB_AfterWorldUpdate(WorldEditorAPI api, IEntitySource src, float timeSlice)
	{
		NS_RiverMaskEntity mask = NS_RiverMaskEntity.Cast(api.SourceToEntity(src));
		if (mask)
			mask.HideCovered(api, src);
	}

	//------------------------------------------------------------------------------------------------
	static override void _WB_OnDelete(WorldEditorAPI api, IEntitySource src)
	{
		NS_RiverMaskEntity mask = NS_RiverMaskEntity.Cast(api.SourceToEntity(src));
		if (mask)
			mask.ShowCovered(api, src);
	}
#endif
}

//! A river laid over one the world already has draws two surfaces, and the lower one reads through the
//! upper wherever it is within the water's visibility, a metre for river water. A sub-scene cannot
//! delete an entity it inherits, so the covered river is removed once the world is running, and in the
//! editor, which would not save that, it is hidden instead.
//!
//! A river the world came with has no name and cannot be given one in the editor, and the only thing
//! that identifies it there is its GUID, which no script can read while the game runs. So the GUID is
//! resolved to a point on that river here in the editor, and that point is what finds it later.
//!
//! A lake carries a name instead, and keeps it once the world is running, so its name is the whole
//! handle. What the name finds is the outline; the generator that draws the water is a separate
//! entity by then, standing on its own inside the outline's bounds, so that is what is looked for
//! there and removed.
class NS_RiverMaskEntity : GenericEntity
{
	[Attribute("", UIWidgets.EditBox, "GUID of the river to hide, as it reads on that river in World Editor.", category: "River mask")]
	protected string m_sRiverGUID;

	[Attribute("", UIWidgets.EditBox, "Name of the lake to hide, as it reads in World Editor. A lake has a name there where a river has none, so this needs no GUID.", category: "River mask")]
	protected string m_sLakeName;

	[Attribute("0 0 0", UIWidgets.EditBox, "Written here from the GUID while editing: a point on that river, which is how it is picked out once the world is running. Nothing to type in.", category: "River mask")]
	protected vector m_vOnTheRiver;

	protected static const float PICKED_WITHIN = 2;
	protected static const float SAME_BOUNDS = 0.5;

	//! held only for the span of one query, which hands its results back a callback at a time
	protected ref array<IEntity> m_aLakes;
	protected vector m_vOutlineMins;
	protected vector m_vOutlineMaxs;

#ifdef WORKBENCH
	//! what each mask has hidden since the world was opened, by the mask's source, which outlives the
	//! editor rebuilding the entity on every change; something shown again by hand stays shown
	protected static ref map<IEntitySource, ref array<IEntitySource>> s_mHid = new map<IEntitySource, ref array<IEntitySource>>();
#endif

	//------------------------------------------------------------------------------------------------
	void NS_RiverMaskEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	//------------------------------------------------------------------------------------------------
	override void EOnInit(IEntity owner)
	{
		// the editor builds this entity too, and has nothing for it to do
		if (!GetGame() || !GetGame().InPlayMode() || !GetGame().GetCallqueue())
			return;

		if (m_sRiverGUID.IsEmpty() && m_sLakeName.IsEmpty())
		{
			Print("NS_RIVER_MASK has neither a River GUID nor a Lake Name; this hides nothing", LogLevel.WARNING);
			return;
		}

		if (!m_sRiverGUID.IsEmpty() && m_vOnTheRiver.LengthSq() < 0.001)
		{
			Print("NS_RIVER_MASK '" + m_sRiverGUID + "' was never found in the editor, so there is no river to hide; open the world in World Editor and set the GUID again", LogLevel.WARNING);
			return;
		}

		// a river inherited from the parent world is not there to remove yet, so let a frame pass
		GetGame().GetCallqueue().CallLater(Hide, 0, false);
	}

	//------------------------------------------------------------------------------------------------
	protected void Hide()
	{
		if (!m_sLakeName.IsEmpty())
			HideLake();

		if (m_sRiverGUID.IsEmpty())
			return;

		HideRiver();
	}

	//! The outline keeps its name into the running world, and its bounds are where the generator that
	//! draws the water stands, so the name is enough to reach the water without a point to aim at.
	//------------------------------------------------------------------------------------------------
	protected void HideLake()
	{
		IEntity outline = GetWorld().FindEntityByName(m_sLakeName);
		if (!outline)
		{
			Print("NS_RIVER_MASK nothing in this world is named '" + m_sLakeName + "'", LogLevel.WARNING);
			return;
		}

		outline.GetWorldBounds(m_vOutlineMins, m_vOutlineMaxs);

		m_aLakes = {};
		GetWorld().QueryEntitiesByAABB(m_vOutlineMins, m_vOutlineMaxs, FoundLake, null, EQueryEntitiesFlags.ALL);
		if (m_aLakes.IsEmpty())
		{
			Print("NS_RIVER_MASK '" + m_sLakeName + "' draws no lake of its own size, so there is nothing to hide", LogLevel.WARNING);
			return;
		}

		if (m_aLakes.Count() > 1)
			Print(string.Format("NS_RIVER_MASK %1 lakes stand on the bounds of '%2'; all of them are being removed", m_aLakes.Count(), m_sLakeName), LogLevel.WARNING);

		foreach (IEntity lake : m_aLakes)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(lake);
		}

		Print("NS_RIVER_MASK hid the lake named " + m_sLakeName, LogLevel.NORMAL);
		m_aLakes = null;
	}

	//! A lake of ours laid over this one stands inside the same bounds, so what tells the two apart is
	//! that a generator's own bounds are its outline's: the one that matches is the one the name found.
	//------------------------------------------------------------------------------------------------
	protected bool FoundLake(IEntity entity)
	{
		if (!LakeGeneratorEntity.Cast(entity))
			return true;

		vector mins;
		vector maxs;
		entity.GetWorldBounds(mins, maxs);
		if (vector.Distance(mins, m_vOutlineMins) < SAME_BOUNDS && vector.Distance(maxs, m_vOutlineMaxs) < SAME_BOUNDS)
			m_aLakes.Insert(entity);

		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void HideRiver()
	{
		array<RiverEntity> rivers = {};
		RiverEntity.GetExistingInstances(rivers);

		RiverEntity found;
		float nearest = PICKED_WITHIN * PICKED_WITHIN;
		foreach (RiverEntity river : rivers)
		{
			array<vector> centres = {};
			array<float> widths = {};
			if (!river || river.GetWorld() != GetWorld() || !river.GetCentralPolyline(centres, widths))
				continue;

			foreach (vector centre : centres)
			{
				float apart = vector.DistanceSq(centre, m_vOnTheRiver);
				if (apart >= nearest)
					continue;

				nearest = apart;
				found = river;
			}
		}

		if (!found)
		{
			Print(string.Format("NS_RIVER_MASK no river runs within %1 m of %2, where '%3' was found in the editor", PICKED_WITHIN, m_vOnTheRiver.ToString(false), m_sRiverGUID), LogLevel.WARNING);
			return;
		}

		// in a running world a generator has no parent and its spline has no children, so the generator
		// is what there is to remove; its water part goes with it
		ShapeEntity carrier = ShapeEntity.Cast(found.GetParent());
		if (carrier)
			SCR_EntityHelper.DeleteEntityAndChildren(carrier);
		else
			SCR_EntityHelper.DeleteEntityAndChildren(found);

		Print("NS_RIVER_MASK hid the river at " + m_vOnTheRiver.ToString(false) + ", GUID " + m_sRiverGUID, LogLevel.NORMAL);
	}

#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (key != "m_sRiverGUID" && key != "m_sLakeName")
			return false;

		// what the old value named is shown again, and the rebuilt mask hides what the new one names
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource mine;
		if (api)
			mine = api.EntityToSource(this);
		if (mine)
			ShowCovered(api, mine);

		if (key == "m_sRiverGUID")
			Resolve(src);

		return false;
	}

	//! What this covers is hidden once each time the world is opened, so the world looks here as it will run
	//------------------------------------------------------------------------------------------------
	void HideCovered(notnull WorldEditorAPI api, IEntitySource src)
	{
		if (s_mHid.Contains(src))
			return;

		array<IEntitySource> covered = {};
		Covered(api, covered);
		s_mHid.Insert(src, covered);
		foreach (IEntitySource coveredSrc : covered)
		{
			api.SetEntityVisible(coveredSrc, false, true);
		}
	}

	//! Deleting this keeps what it covers, so that is shown again unless another mask still covers it
	//------------------------------------------------------------------------------------------------
	void ShowCovered(notnull WorldEditorAPI api, IEntitySource src)
	{
		array<IEntitySource> covered = s_mHid.Get(src);
		s_mHid.Remove(src);
		if (!covered)
			return;

		foreach (IEntitySource coveredSrc : covered)
		{
			if (!StillCovered(coveredSrc))
				api.SetEntityVisible(coveredSrc, true, true);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected static bool StillCovered(IEntitySource coveredSrc)
	{
		foreach (IEntitySource maskSrc, array<IEntitySource> covered : s_mHid)
		{
			if (covered.Contains(coveredSrc))
				return true;
		}

		return false;
	}

	//! What the running world loses: the river's spline with everything on it, and the lake's outline
	//! with its water
	//------------------------------------------------------------------------------------------------
	protected void Covered(notnull WorldEditorAPI api, notnull array<IEntitySource> covered)
	{
		if (!m_sRiverGUID.IsEmpty())
		{
			RiverEntity river = RiverWithGUID(api, m_sRiverGUID);
			IEntity carrier = river;
			if (river && river.GetParent())
				carrier = river.GetParent();

			IEntitySource carrierSrc;
			if (carrier)
				carrierSrc = api.EntityToSource(carrier);

			if (carrierSrc)
				covered.Insert(carrierSrc);
			else
				Print("NS_RiverMaskEntity: no river in this world carries GUID " + m_sRiverGUID + ", so none is hidden", LogLevel.WARNING);
		}

		if (!m_sLakeName.IsEmpty())
		{
			IEntity outline = GetWorld().FindEntityByName(m_sLakeName);
			IEntitySource outlineSrc;
			if (outline)
				outlineSrc = api.EntityToSource(outline);

			if (outlineSrc)
				covered.Insert(outlineSrc);
			else
				Print("NS_RiverMaskEntity: nothing in this world is named '" + m_sLakeName + "', so no lake is hidden", LogLevel.WARNING);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected RiverEntity RiverWithGUID(notnull WorldEditorAPI api, string guid)
	{
		array<RiverEntity> rivers = {};
		RiverEntity.GetExistingInstances(rivers);
		foreach (RiverEntity river : rivers)
		{
			IEntitySource riverSrc;
			if (river && river.GetWorld() == GetWorld())
				riverSrc = api.EntityToSource(river);

			string riverGUID;
			if (riverSrc && riverSrc.Get("GUID", riverGUID) && riverGUID == guid)
				return river;
		}

		return null;
	}

	//! Only the editor can read a river's GUID, so this is the one place the two can be matched up.
	//------------------------------------------------------------------------------------------------
	protected void Resolve(BaseContainer src)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api || api.UndoOrRedoIsRestoring())
			return;

		IEntitySource mine = api.EntityToSource(this);
		if (!mine || !src)
			return;

		// the key that just changed is in the container; this instance still carries the old one
		string wanted;
		src.Get("m_sRiverGUID", wanted);

		vector at = vector.Zero;
		RiverEntity river;
		if (!wanted.IsEmpty())
			river = RiverWithGUID(api, wanted);

		array<vector> centres = {};
		array<float> widths = {};
		if (river && river.GetCentralPolyline(centres, widths) && !centres.IsEmpty())
			at = centres[centres.Count() / 2];

		array<ref ContainerIdPathEntry> noPath = {};
		api.BeginEntityAction();
		api.SetVariableValue(mine, noPath, "m_vOnTheRiver", at.ToString(false));
		api.EndEntityAction();

		if (wanted.IsEmpty())
			return;

		if (at.LengthSq() < 0.001)
			Print("NS_RiverMaskEntity: no river in this world carries GUID " + wanted, LogLevel.WARNING);
		else
			Print("NS_RiverMaskEntity: GUID " + wanted + " is the river through " + at.ToString(false), LogLevel.NORMAL);
	}
#endif
}
