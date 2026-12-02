#ifndef PC_DISCORD_H
#define PC_DISCORD_H
/* The player's Discord activity (pc_discord.c), off unless the build has the app's id. Called every frame: on 0 clears
 * it; details and state are its two lines, party how many of party_max are in (0 for none). */
/* Whether this build can show it (desktop, with the app id). */
int discord_available(void);
void discord_activity(int on, const char *details, const char *state, int party, int party_max);
/* Clears the activity and closes the link, before the app quits. */
void discord_close(void);
#endif
