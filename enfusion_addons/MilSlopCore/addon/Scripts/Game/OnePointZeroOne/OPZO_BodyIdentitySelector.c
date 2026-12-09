// Pure integer selection helpers. Supplying the draw makes every boundary
// deterministic while production callers use Math.RandomInt().
class OPZO_BodyIdentitySelector
{
	static const int MAX_SHARE = 1000000;
	static const int MAX_POLICY_KEY_LENGTH = 64;

	static bool ValidatePolicyKey(string policyKey, out string rejectionReason)
	{
		rejectionReason = "";
		if (policyKey.IsEmpty() || policyKey.Length() > MAX_POLICY_KEY_LENGTH)
		{
			rejectionReason = "selection policy key is empty or exceeds 64 characters";
			return false;
		}

		if (policyKey.IndexOf(" ") >= 0
			|| policyKey.IndexOf("\t") >= 0
			|| policyKey.IndexOf("\n") >= 0)
		{
			rejectionReason = "selection policy key cannot contain whitespace";
			return false;
		}

		return true;
	}

	static bool ValidateShares(int menShare, int womenShare, out string rejectionReason)
	{
		rejectionReason = "";
		if (menShare < 0 || menShare > MAX_SHARE)
		{
			rejectionReason = "MEN share must be an integer in [0, 1000000]";
			return false;
		}

		if (womenShare < 0 || womenShare > MAX_SHARE)
		{
			rejectionReason = "WOMEN share must be an integer in [0, 1000000]";
			return false;
		}

		if (menShare == 0 && womenShare == 0)
		{
			rejectionReason = "MEN and WOMEN shares cannot both be zero";
			return false;
		}

		return true;
	}

	static bool TrySelectGender(
		int menShare,
		int womenShare,
		int draw,
		out OPZO_BodyIdentityGender gender,
		out string rejectionReason)
	{
		gender = OPZO_BodyIdentityGender.UNASSIGNED;
		if (!ValidateShares(menShare, womenShare, rejectionReason))
			return false;

		int total = menShare + womenShare;
		if (draw < 0 || draw >= total)
		{
			rejectionReason = string.Format("gender draw must be in [0, %1)", total);
			return false;
		}

		if (draw < menShare)
			gender = OPZO_BodyIdentityGender.MEN;
		else
			gender = OPZO_BodyIdentityGender.WOMEN;

		return true;
	}

	static int SelectProfileIndex(int profileCount, int draw)
	{
		if (profileCount <= 0 || draw < 0 || draw >= profileCount)
			return -1;

		return draw;
	}
}
