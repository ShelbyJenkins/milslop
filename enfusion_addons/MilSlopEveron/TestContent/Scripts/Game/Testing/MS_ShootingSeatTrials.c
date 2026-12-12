modded class STS_VehicleComponent
{
	[Attribute(desc: "Names of native passenger compartments to try as shooting seats on this test vehicle, separated by spaces."), RplProp(onRplName: "ForgetSeats")]
	protected string m_sPassengerSeats;

	override protected void ApplyProfile(IEntity owner, BaseCompartmentManagerComponent compartments)
	{
		super.ApplyProfile(owner, compartments);
		if (m_sPassengerSeats.IsEmpty())
			return;

		array<string> names = {};
		m_sPassengerSeats.Split(" ", names, true);
		Resource defaults = BaseContainerTools.CreateContainer("STS_NamedSeat");
		foreach (string name : names)
		{
			BaseCompartmentSlot slot = compartments.FindCompartmentByName(name);
			if (!CargoCompartmentSlot.Cast(slot) || slot.STS_GetSeat())
				continue;

			STS_NamedSeat seat = STS_NamedSeat.Cast(BaseContainerTools.CreateInstanceFromContainer(defaults.GetResource().ToBaseContainer()));
			seat.m_sCompartment = name;
			seat.m_bNativeWeaponObstruction = true;
			slot.STS_ApplyProfile(seat);
		}
	}
}
