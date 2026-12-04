struct u { char alsa[16]; };
int f(struct u *p) { char hwid[sizeof(p->alsa)]; return hwid[0]; }
