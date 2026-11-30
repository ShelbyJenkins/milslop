[ComponentEditorProps(category: "GameScripted/Jumping Duckmobile", description: "Helps the duck carry its speed through a tree it knocks down.")]
class DKM_TreeImpactComponentClass : ScriptComponentClass {}

class DKM_TreeImpactComponent : ScriptComponent
{
	protected static const float MIN_IMPACT_SPEED = 4;
	protected static const float EXTRA_DAMAGE_PER_IMPULSE = 0.3;
	protected static const float RETAINED_SPEED_FRACTION = 0.8;

	void OnTreeImpact(Tree tree, Contact contact)
	{
		vector incoming = contact.VelocityBefore2;
		incoming[1] = 0;
		float speed = incoming.Length();
		if (speed < MIN_IMPACT_SPEED)
			return;

		vector direction = incoming / speed;
		if (tree.GetCurrentHealth() > 0)
		{
			if (Math.AbsFloat(vector.Dot(incoming, contact.Normal)) < MIN_IMPACT_SPEED)
				return;

			vector hit[3];
			hit[0] = contact.Position;
			hit[1] = direction;
			hit[2] = contact.Normal;
			tree.HandleDamage(EDamageType.COLLISION, contact.Impulse * EXTRA_DAMAGE_PER_IMPULSE, hit);
			if (tree.GetCurrentHealth() > 0)
				return;
		}

		float lostToContact = speed - vector.Dot(contact.VelocityAfter2, direction);
		if (lostToContact <= 0)
			return;

		float targetSpeed = speed * RETAINED_SPEED_FRACTION;
		RpcDo_CarryThrough(direction, targetSpeed, lostToContact);
		RplComponent rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (rpl && !rpl.IsOwner())
			Rpc(RpcDo_CarryThrough, direction, targetSpeed, lostToContact);
	}

	// Wait until physics has resolved every contact on the falling trunk.
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_CarryThrough(vector direction, float targetSpeed, float lostToContact)
	{
		GetGame().GetCallqueue().Call(RestoreMomentum, direction, targetSpeed, lostToContact);
	}

	protected void RestoreMomentum(vector direction, float targetSpeed, float lostToContact)
	{
		Physics body = GetOwner().GetPhysics();
		if (!body)
			return;

		float shortfall = targetSpeed - vector.Dot(body.GetVelocity(), direction);
		float restore = Math.Min(lostToContact, shortfall);
		if (restore > 0)
			body.ApplyImpulse(direction * (body.GetMass() * restore));
	}
}

modded class Tree
{
	override protected void OnFilteredContact(IEntity owner, IEntity other, Contact contact)
	{
		DKM_TreeImpactComponent duck;
		if (!Replication.IsClient() && GetCurrentHealth() > 0)
		{
			// The shell has its own collider, so look up the vehicle from either part.
			duck = DKM_TreeImpactComponent.Cast(other.GetRootParent().FindComponent(DKM_TreeImpactComponent));
		}

		super.OnFilteredContact(owner, other, contact);
		if (duck)
			duck.OnTreeImpact(this, contact);
	}
}
