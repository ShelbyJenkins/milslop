//! Lets the vanilla push and unflip actions recover a boat. Vanilla refuses swimmers, the crew of a
//! capsized boat, and caps a player at 1 N per kg, too little to slide a hull resting on its keel.
//! Here the cap is the action's own Mass to force, which vanilla leaves at 1 on every push.
modded class SCR_PushVehicleAction
{
	[Attribute("0", UIWidgets.CheckBox, "Also show to swimming players, such as the crew of a capsized boat.")]
	protected bool m_bShowToSwimmers;

	//------------------------------------------------------------------------------------------------
	override bool CanBeShownScript(IEntity user)
	{
		if (super.CanBeShownScript(user))
			return true;

		if (!m_bShowToSwimmers)
			return false;

		// A swimmer is never seated, prone or standing on the vehicle, so of the vanilla checks only
		// getting in or out and the speed limits still apply.
		ChimeraCharacter character = ChimeraCharacter.Cast(user);
		if (!character)
			return false;

		CharacterControllerComponent controller = character.GetCharacterController();
		if (!controller || !controller.IsSwimming())
			return false;

		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		if (access && (access.IsGettingIn() || access.IsGettingOut()))
			return false;

		Physics physics = GetOwner().GetRootParent().GetPhysics();
		if (!physics)
			return false;

		if (m_fLinearSpeedLimit > 0 && physics.GetVelocity().LengthSq() > m_fLinearSpeedLimit * m_fLinearSpeedLimit)
			return false;

		return m_fAngularSpeedLimit <= 0 || physics.GetAngularVelocity().LengthSq() <= m_fAngularSpeedLimit * m_fAngularSpeedLimit;
	}

	//------------------------------------------------------------------------------------------------
	override protected float GetMaxForceToMassFactor()
	{
		return m_fMassToForce;
	}
}
