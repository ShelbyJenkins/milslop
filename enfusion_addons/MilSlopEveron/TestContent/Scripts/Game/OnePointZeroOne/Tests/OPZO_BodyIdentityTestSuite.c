class OPZO_BodyIdentityTestSuite
{
	static bool Run(out string summary)
	{
		int passed;
		int total;
		OPZO_BodyIdentityGender gender;
		string reason;

		Record(
			OPZO_BodyIdentitySelector.ValidatePolicyKey(
				"fixture.team-a",
				reason
			),
			"scoped policy key validates",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidatePolicyKey("", reason),
			"empty policy key rejected",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidatePolicyKey("invalid policy", reason),
			"policy key whitespace rejected",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidatePolicyKey(
				"12345678901234567890123456789012345678901234567890123456789012345",
				reason
			),
			"oversized policy key rejected",
			passed,
			total
		);

		Record(
			OPZO_BodyIdentitySelector.ValidateShares(101, 100, reason),
			"default shares validate",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.ValidateShares(0, 1, reason),
			"zero MEN share validates",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.ValidateShares(1, 0, reason),
			"zero WOMEN share validates",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidateShares(-1, 1, reason),
			"negative share rejected",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidateShares(1, -1, reason),
			"second negative share rejected",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidateShares(1000001, 1, reason),
			"excessive MEN share rejected",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidateShares(1, 1000001, reason),
			"excessive WOMEN share rejected",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.ValidateShares(0, 0, reason),
			"all-zero shares rejected",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.ValidateShares(1000000, 1000000, reason),
			"maximum shares validate without overflow",
			passed,
			total
		);

		OPZO_GenderShares partialShares = new OPZO_GenderShares();
		partialShares.WOMEN = 1;
		Record(
			!OPZO_BodyIdentitySelector.ValidateShares(
				partialShares.MEN,
				partialShares.WOMEN,
				reason
			),
			"missing JSON share remains invalid",
			passed,
			total
		);

		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(1, 0, 0, gender, reason)
				&& gender == OPZO_BodyIdentityGender.MEN,
			"MEN-only selection",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(0, 1, 0, gender, reason)
				&& gender == OPZO_BodyIdentityGender.WOMEN,
			"WOMEN-only selection",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(101, 100, 100, gender, reason)
				&& gender == OPZO_BodyIdentityGender.MEN,
			"default MEN upper boundary",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(101, 100, 101, gender, reason)
				&& gender == OPZO_BodyIdentityGender.WOMEN,
			"default WOMEN lower boundary",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(101, 100, 200, gender, reason)
				&& gender == OPZO_BodyIdentityGender.WOMEN,
			"default final draw",
			passed,
			total
		);
		Record(
			!OPZO_BodyIdentitySelector.TrySelectGender(101, 100, 201, gender, reason),
			"exclusive upper draw rejected",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(1, 1, 0, gender, reason)
				&& gender == OPZO_BodyIdentityGender.MEN,
			"even shares first draw",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(1, 1, 1, gender, reason)
				&& gender == OPZO_BodyIdentityGender.WOMEN,
			"even shares second draw",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.TrySelectGender(
				1000000,
				1000000,
				1999999,
				gender,
				reason
			) && gender == OPZO_BodyIdentityGender.WOMEN,
			"maximum combined draw",
			passed,
			total
		);

		Record(
			OPZO_BodyIdentitySelector.SelectProfileIndex(2, 0) == 0,
			"profile first draw",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.SelectProfileIndex(2, 1) == 1,
			"profile final draw",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.SelectProfileIndex(2, 2) == -1,
			"profile exclusive upper draw rejected",
			passed,
			total
		);
		Record(
			OPZO_BodyIdentitySelector.SelectProfileIndex(0, 0) == -1,
			"empty profile pool rejected",
			passed,
			total
		);

		summary = string.Format("%1/%2 deterministic integer-selector tests passed", passed, total);
		return passed == total;
	}

	protected static void Record(
		bool condition,
		string testName,
		inout int passed,
		inout int total)
	{
		total++;
		if (condition)
		{
			passed++;
			return;
		}

		PrintFormat(
			"OnePointZeroOne Validation: deterministic test FAILED name='%1'",
			testName,
			level: LogLevel.ERROR
		);
	}
}
