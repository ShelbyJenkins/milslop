//! Native remote character physics can retain an old parent pose when its owner's input stalls.
//! Suppress only that misplaced capsule's push layer; preserve hit geometry and restore on recovery.
class CBM_DeckCharacterCollision
{
	protected static ref map<IEntity, int> s_Suppressed = new map<IEntity, int>();

	static void Restore(bool all = false)
	{
		for (int index = s_Suppressed.Count() - 1; index >= 0; index--)
		{
			IEntity entity = s_Suppressed.GetKey(index);
			int original = s_Suppressed.GetElement(index);
			Physics physics;
			if (entity && !entity.IsDeleted())
				physics = entity.GetPhysics();
			if (physics && physics.GetInteractionLayer() == (original & ~EPhysicsLayerDefs.CharCollide))
			{
				if (!all && IsStale(ChimeraCharacter.Cast(entity)))
					continue;
				physics.SetInteractionLayer(original);
			}
			// A native seat/death transition may already have selected another layer.
			s_Suppressed.Remove(entity);
		}
	}

	static void Suppress(ChimeraCharacter character)
	{
		if (!IsStale(character))
			return;
		Physics physics = character.GetPhysics();
		if (!physics)
			return;
		int original = physics.GetInteractionLayer();
		if (!(original & EPhysicsLayerDefs.CharCollide))
			return;
		s_Suppressed.Set(character, original);
		physics.SetInteractionLayer(original & ~EPhysicsLayerDefs.CharCollide);
	}

	protected static bool IsStale(ChimeraCharacter character)
	{
		if (!character || character == SCR_PlayerController.GetLocalControlledEntity() || character.IsInVehicle())
			return false;
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!animation || animation.IsRagdollActive() || !animation.PhysicsIsLinked())
			return false;
		IEntity linked = animation.GetLinkedEntity();
		if (!linked || !linked.GetRootParent().FindComponent(CBM_FlightDeckComponent))
			return false;
		vector physical[4], shown[4];
		animation.PhysicsGetTransformWS(physical);
		character.GetWorldTransform(shown);
		return vector.Distance(physical[3], shown[3]) > 0.5;
	}
}
