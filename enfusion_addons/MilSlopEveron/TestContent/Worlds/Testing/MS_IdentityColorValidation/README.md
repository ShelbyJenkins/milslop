# Mil Slop identity color validation

`MS_IdentityColorValidation.ent` checks color assignment, reconnect retention,
numeric player-ID reuse, and color replacement on respawn. It marks the test
identity's death, then uses the production spawn and color-assignment paths.
The old color stays reserved after the new profile receives its color.

Run the world on the authority. The log reports
`MS_IDENTITY_COLOR_VALIDATION result=pass` or `result=fail`.
