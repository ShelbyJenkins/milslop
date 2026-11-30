//! Measure the bob actually added to the camera, before look input and ship motion can confuse it.
modded class SCR_CharacterCameraHandlerComponent
{
	protected bool m_bCBMViewSample;
	protected bool m_bCBMViewRead;
	protected float m_fCBMViewAt;
	protected float m_fCBMViewAngle;
	protected float m_fCBMViewOffset;

	override float AddViewBobToTransform(inout vector pOutTransform[4], float pBobScale, bool pAllowTranslation)
	{
		vector before[4];
		Math3D.MatrixCopy(pOutTransform, before);
		float scale = super.AddViewBobToTransform(pOutTransform, pBobScale, pAllowTranslation);
		if (m_bCBMViewRead)
		{
			m_fCBMViewAngle = 0;
			m_fCBMViewOffset = 0;
		}
		m_bCBMViewSample = true;
		m_bCBMViewRead = false;
		m_fCBMViewAt = m_OwnerCharacter.GetWorld().GetWorldTime();
		for (int axis = 0; axis < 3; axis++)
		{
			float angle = 2 * Math.Asin(Math.Clamp(vector.Distance(before[axis], pOutTransform[axis]) * 0.5, 0, 1)) * Math.RAD2DEG;
			m_fCBMViewAngle = Math.Max(m_fCBMViewAngle, angle);
		}
		m_fCBMViewOffset = Math.Max(m_fCBMViewOffset, vector.Distance(before[3], pOutTransform[3]));
		return scale;
	}

	//! V: physically linked to this deck, speed relative to it, added bob degrees and metres.
	//! Camera keyframes run at physics rate; retain their sample on intervening drawn frames.
	string CBMC_TakeDeckViewSample(IEntity ship)
	{
		if (!m_bCBMViewSample || m_OwnerCharacter.GetWorld().GetWorldTime() - m_fCBMViewAt > 100)
			return string.Empty;
		IEntity linked = m_AnimationComponent.GetLinkedEntity();
		bool onDeck = m_AnimationComponent.PhysicsIsLinked() && linked && linked.GetRootParent() == ship;
		string row = string.Format("V,%1,%2,%3,%4", onDeck, m_AnimationComponent.PhysicsGetLocalVelocity().Length().ToString(-1, 5), m_fCBMViewAngle.ToString(-1, 5), m_fCBMViewOffset.ToString(-1, 5));
		m_bCBMViewRead = true;
		return row;
	}
}
