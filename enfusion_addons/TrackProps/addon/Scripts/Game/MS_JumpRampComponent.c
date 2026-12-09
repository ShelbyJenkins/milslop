[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Removes the jump's hidden drive surfaces when one of its boards is destroyed.")]
class MS_JumpRampComponentClass : MS_RampPreviewComponentClass
{
}

class MS_JumpRampComponent : MS_RampPreviewComponent
{
	protected bool m_bTornDown;

	//! A broken board leaves the ramp before it is deleted. Waits a frame, as the board may be going with the whole ramp.
	override protected void OnChildRemoved(IEntity parent, IEntity child)
	{
		if (!m_bTornDown && GetGame() && !SCR_Global.IsEditMode(parent) && child.FindComponent(MS_JumpRampBoardComponent))
			GetGame().GetCallqueue().CallLater(Release);
	}

	//! Every machine removes its own copy of the drive surfaces, so only the boards are left to drive on.
	protected void Release()
	{
		IEntity child = GetOwner().GetChildren();
		while (child)
		{
			IEntity next = child.GetSibling();
			if (!child.FindComponent(MS_JumpRampBoardComponent))
				delete child;
			child = next;
		}
	}

	override void OnDelete(IEntity owner)
	{
		m_bTornDown = true;
		if (GetGame())
			GetGame().GetCallqueue().Remove(Release);
		super.OnDelete(owner);
	}
}

[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Marks a board of a jump ramp.")]
class MS_JumpRampBoardComponentClass : ScriptComponentClass
{
}

class MS_JumpRampBoardComponent : ScriptComponent
{
}
