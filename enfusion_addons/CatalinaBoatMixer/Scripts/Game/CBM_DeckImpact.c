//! Contact exposes the other body's velocity; the native effect callback does not.
modded class SCR_VehicleDamageManagerComponent
{
	override protected void OnFilteredContact(IEntity owner, IEntity other, Contact contact)
	{
		if (m_ImpactEffectComponent)
		{
			bool deck = other && CBM_FlightDeckComponent.OnSameDeck(owner.GetRootParent(), other.GetRootParent());
			m_ImpactEffectComponent.CBM_SetImpactFrame(deck, contact.VelocityBefore2);
		}
		super.OnFilteredContact(owner, other, contact);
	}
}

modded class SCR_ImpactEffectComponent
{
	protected vector m_vCBMImpactFrame;
	protected bool m_bCBMDeckImpact;

	void CBM_SetImpactFrame(bool deck, vector frame)
	{
		m_vCBMImpactFrame = frame;
		m_bCBMDeckImpact = deck;
	}

	override void OnImpact(notnull IEntity other, float impulse, vector impactPosition, vector impactNormal, GameMaterial mat, vector velocityBefore = vector.Zero, vector velocityAfter = vector.Zero)
	{
		bool deck = m_bCBMDeckImpact;
		m_bCBMDeckImpact = false;
		if (CBM_IsRemoteDeckProxy())
			return;
		if (deck)
		{
			// Closing speed drives impacts; tangential carry or sliding must not amplify support contacts.
			// The normal velocity change is preserved, and the damage manager keeps its original contact.
			vector normal = impactNormal.Normalized();
			velocityBefore = normal * vector.Dot(velocityBefore - m_vCBMImpactFrame, normal);
			velocityAfter = normal * vector.Dot(velocityAfter - m_vCBMImpactFrame, normal);
		}
		super.OnImpact(other, impulse, impactPosition, impactNormal, mat, velocityBefore, velocityAfter);
	}

	// Remote deck bodies consume native effect RPCs, without rebuilding effects from rounded contacts.
	override protected bool IsPhysicActive()
	{
		return !CBM_IsRemoteDeckProxy() && super.IsPhysicActive();
	}

	protected bool CBM_IsRemoteDeckProxy()
	{
		IEntity body = GetOwner().GetRootParent();
		RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
		return replication && replication.IsProxy() && !replication.IsOwnerProxy() && CBM_FlightDeckComponent.OnSameDeck(body, body);
	}
}
