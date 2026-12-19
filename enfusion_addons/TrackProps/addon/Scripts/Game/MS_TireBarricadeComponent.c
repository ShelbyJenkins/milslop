[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Sets the direction of the painted arrows.")]
class MS_TireBarricadeComponentClass : ScriptComponentClass {}

class MS_TireBarricadeComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Reverse the painted arrows.", category: "Barricade"), RplProp(onRplName: "ApplyFlip")]
	protected bool m_bFlipArrows;

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner)) return;
		TP_TireActivity.Register(owner);
		if (m_bFlipArrows)
			GetGame().GetCallqueue().CallLater(InitArrows);
	}

	override void OnDelete(IEntity owner)
	{
		TP_TireActivity.Unregister(owner);
		if (GetGame())
			GetGame().GetCallqueue().Remove(InitArrows);
	}

	protected void InitArrows()
	{
		if (!Replication.IsClient())
			Replication.BumpMe();
		ApplyFlip();
	}

	protected void ApplyFlip()
	{
		if (!System.IsConsoleApp())
			PaintArrows(GetOwner());
	}

	protected void PaintArrows(IEntity entity)
	{
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling())
		{
			ST_SurfaceTextComponent label = ST_SurfaceTextComponent.Cast(child.FindComponent(ST_SurfaceTextComponent));
			if (label)
			{
				string flipped;
				if (m_bFlipArrows)
				{
					flipped = label.GetText();
					flipped.Replace("❰", "\t");
					flipped.Replace("❱", "❰");
					flipped.Replace("\t", "❱");
				}
				label.SetTextOverride(flipped);
			}
			PaintArrows(child);
		}
	}

#ifdef WORKBENCH
	protected bool m_bArrowsPending = true;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override bool _WB_OnKeyChanged(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		m_bArrowsPending = true;
		return false;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!m_bArrowsPending || !SCR_Global.IsEditMode())
			return;
		m_bArrowsPending = false;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("m_bFlipArrows", m_bFlipArrows);
		PaintArrows(owner);
	}
#endif
}
