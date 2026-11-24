//! The Workbench Play callback and standalone ocean test world supply the actual assignment.
//! Runtime prefab data can describe the Eden ancestor's ocean materials rather than the world's.
class NS_OceanMaterialBinding
{
	protected static BaseWorld s_SourceWorld;
	protected static ResourceName s_Simulation;
	protected static ResourceName s_Surface;
	protected static bool s_SourceKnown;
	protected static BaseWorld s_WindWorld;
	protected static ResourceName s_WindSimulation;
	protected static float s_WindAngle;

	// Native Material exposes setters but no live parameter getter.
	static void RecordWindAngle(BaseWorld world, ResourceName simulation, float degrees)
	{
		s_WindWorld = world;
		s_WindSimulation = simulation;
		s_WindAngle = degrees;
	}

	static bool GetWindAngle(BaseWorld world, ResourceName simulation, out float degrees)
	{
		if (!world || world != s_WindWorld || (!simulation.IsEmpty() && !SameResource(simulation,s_WindSimulation))) return false;
		degrees = s_WindAngle;
		return true;
	}

	static void ClearWindAngle(BaseWorld world, ResourceName simulation)
	{
		if (world != s_WindWorld || !SameResource(simulation,s_WindSimulation)) return;
		s_WindWorld = null;
		s_WindSimulation = "";
	}

	static void SetWorldSource(BaseWorld world, ResourceName simulation, ResourceName surface, bool known)
	{
		s_SourceWorld = world;
		s_Simulation = simulation;
		s_Surface = surface;
		s_SourceKnown = known && world && !simulation.IsEmpty() && !surface.IsEmpty();
	}

	static void ClearWorldSource()
	{
		s_WindWorld = null;
		s_WindSimulation = "";
		s_SourceKnown = false;
		s_SourceWorld = null;
		s_Simulation = "";
		s_Surface = "";
	}

	static bool GetWorldSource(BaseWorld world, out ResourceName simulation, out ResourceName surface)
	{
		if (!s_SourceKnown || !world || world != s_SourceWorld)
			return false;
		simulation = s_Simulation;
		surface = s_Surface;
		return true;
	}

	static bool SameResource(ResourceName a, ResourceName b)
	{
		if (a.IsEmpty() || b.IsEmpty())
			return false;
		if ((a.IsExternal() || a.IsInternal()) && (b.IsExternal() || b.IsInternal()))
			return a.Substring(1, 16) == b.Substring(1, 16);
		return a == b;
	}

	static bool CanWrite(BaseWorld world, ResourceName simulation, ResourceName surface, out string reason)
	{
		reason = "";
#ifdef WORKBENCH
		if (System.IsConsoleApp())
			return true;
		if (!s_SourceKnown || !world || world != s_SourceWorld)
		{
			reason = "cannot verify this Play session's ocean material binding. Use Nobody's Sea / Edit Sea State Materials with Preview enabled before pressing Play";
			return false;
		}
		if (!SameResource(simulation, s_Simulation) || !SameResource(surface, s_Surface))
		{
			reason = "the controller's ocean material targets do not match the world's assigned pair. Use Nobody's Sea / Edit Sea State Materials with Preview enabled before pressing Play";
			return false;
		}
#endif
		return true;
	}
}
