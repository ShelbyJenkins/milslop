// Deliberately fails to compile. Diagnostics-focused tests load this
// addon to observe compiler errors; the live lifecycle suite never does.

class DTF_BrokenFixture
{
	string BrokenMethod()
	{
		return dtf_undeclared_identifier;
	}
}
