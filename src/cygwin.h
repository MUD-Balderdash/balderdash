/* $Id: cygwin.h,v 1.3.2.2 2006/02/14 11:29:55 kemm Exp $ */

#ifdef __CYGWIN32__

struct cygwin_spell_type
{
    char	*name;
    SPELL_FUN	*fun;
};

struct cygwin_gsn_type
{
    char	*name;
    int16_t	*gsn;
}; 

extern struct cygwin_gsn_type gsn_table[];
extern struct cygwin_spell_type spell_table[];

#ifdef WIN32
struct timezone {
    int tz_minuteswest; /* minutes west of Greenwich */
    int tz_dsttime; /* type of dst correction */
};

__inline int gettimeofday(struct timeval *tv, struct timezone *tz);
#endif

#endif /* MUD_CYGWIN */
