[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Fits the low edge of the jump's entry deck to solid ground.")]
class MS_JumpRampEntryComponentClass : MS_DuckboardRampComponentClass
{
}

class MS_JumpRampEntryComponent : MS_DuckboardRampComponent
{
	[Attribute("0", desc: "Maximum ground extension in metres at prefab scale. Zero disables the extension.", params: "0 inf")]
	protected float m_fGroundFitDistance;

	//! The lower wheel path needs support even when the uphill side of the deck is already buried.
	override protected bool UseGroundSample(float hit, float surface)
	{
		return hit < surface;
	}

	override protected void FitRamp(IEntity owner, array<ref MS_DuckboardRampPiece> pieces)
	{
		if (m_fGroundFitDistance <= 0)
			return;

		Physics body = owner.GetPhysics();
		if (!body || body.GetNumGeoms() != 1)
			return;

		vector frame[4], mins, maxs;
		body.GetGeomWorldTransform(0, frame);
		body.GetGeomDirectBounds(0, mins, maxs);
		vector halfSize = (maxs - mins) * 0.5;
		vector hinge = Vector(0, halfSize[1], -halfSize[2]).Multiply4(frame) + frame[1].Normalized() * LIFT;
		vector forward = frame[2];
		vector outward = Vector(-forward[0], 0, -forward[2]);
		float run = outward.Length();
		if (run <= 0.001)
			return;

		float scale = frame[0].Length();
		float fall = Math.Max(0, forward[1] / run);
		AddWedge(owner, pieces, hinge, outward / run, frame[0].Normalized(), halfSize[0] * scale,
			fall, 0, 0, m_fGroundFitDistance * scale);
	}
}
