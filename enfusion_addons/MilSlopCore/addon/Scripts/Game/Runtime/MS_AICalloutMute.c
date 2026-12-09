// Every AI spoken callout - contact reports, orders, status, idle chatter -
// reaches the voice component as a talk request. SCR_AICommsHandler.CanBypass()
// is Reforger's own test for "transmitting this would be pointless", and every
// caller treats a bypassed request as spoken, so refusing all of them here
// drops the lines without failing a request or disturbing AI behaviour.
// Hit, pain and death voices come from the damage manager instead of a talk
// request, and still play.
modded class SCR_AICommsHandler
{
	override bool CanBypass(SCR_AITalkRequest request = null)
	{
		return true;
	}
}
