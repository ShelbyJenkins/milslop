[ComponentEditorProps(category: "GameScripted/HMAS Adelaide", description: "Makes Adelaide's slotted interior probes follow the boat's visibility in Workbench. Add to the boat root.")]
class CBM_AdelaideProbeVisibilityComponentClass : ScriptComponentClass {}

class CBM_AdelaideProbeVisibilityComponent : ScriptComponent
{
#ifdef WORKBENCH
	protected ref map<EnvironmentProbeEntity, ref array<bool>> m_mEnabledVolumes;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		// Workbench sends these updates to the authored boat, not its spawned slot entities.
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		bool visible = true;
		for (IEntity ancestor = owner; ancestor; ancestor = ancestor.GetParent())
		{
			if (ancestor.GetFlags() & EntityFlags.VISIBLE)
				continue;
			visible = false;
			break;
		}
		if (visible)
		{
			if (!m_mEnabledVolumes)
				return;
			foreach (EnvironmentProbeEntity probe, array<bool> enabled : m_mEnabledVolumes)
			{
				if (!probe)
					continue;
				for (int index = 0; index < Math.Min(enabled.Count(), probe.GetVolumesCount()); index++)
					probe.EnableVolume(index, enabled[index]);
			}
			m_mEnabledVolumes = null;
			return;
		}
		if (m_mEnabledVolumes)
			return;
		SlotManagerComponent manager = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
		if (!manager)
			return;
		m_mEnabledVolumes = new map<EnvironmentProbeEntity, ref array<bool>>();
		array<EntitySlotInfo> slots = {};
		manager.GetSlotInfos(slots);
		// Native probes keep shading their volumes when editor visibility hides the meshes.
		foreach (EntitySlotInfo slot : slots)
		{
			IEntity part = slot.GetAttachedEntity();
			if (!part)
				continue;
			for (IEntity child = part.GetChildren(); child; child = child.GetSibling())
			{
				EnvironmentProbeEntity probe = EnvironmentProbeEntity.Cast(child);
				if (!probe || probe.GetVolumesCount() == 0)
					continue;
				array<bool> enabled = {};
				for (int index = 0; index < probe.GetVolumesCount(); index++)
				{
					enabled.Insert(probe.IsVolumeEnabled(index));
					probe.EnableVolume(index, false);
				}
				m_mEnabledVolumes.Insert(probe, enabled);
			}
		}
		if (m_mEnabledVolumes.IsEmpty())
			m_mEnabledVolumes = null;
	}
#endif
}
