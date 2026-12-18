/***************************************************************************
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,	   *
 *  Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 *									   *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael	   *
 *  Chastain, Michael Quan, and Mitchell Tse.				   *
 *									   *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc	   *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.						   *
 *									   *
 *  Much time and thought has gone into this software and you are	   *
 *  benefitting.  We hope that you share your changes too.  What goes	   *
 *  around, comes around.						   *
 ***************************************************************************/
/***************************************************************************
*	ROM 2.4 is copyright 1993-1998 Russ Taylor			   *
*	ROM has been brought to you by the ROM consortium		   *
*	    Russ Taylor (rtaylor@hypercube.org)				   *
*	    Gabrielle Taylor (gtaylor@hypercube.org)			   *
*	    Brian Moore (zump@rom.org)					   *
*	By using this code, you have agreed to follow the terms of the	   *
*	ROM license, in the file Rom24/doc/rom.license			   *
***************************************************************************/

#include <sys/types.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "interp.h"

//static char const rcsid[] =
//    "$Id: alias.c,v 1.13 2006/01/31 16:07:48 kemm Exp $";


extern	const struct	cmd_type	cmd_table	[];
/*
 * Valid numeric replacements are only $1 .. $9 (makes parsing a little
 * easier, and it's not that much of a limitation anyway.)  Also valid
 * is "$*", which stands for the entire original line after the alias.
 * ";" is used to delimit commands.
 */
/*
 * XXX Unfinished tale... XXX
 */

/*
#define NUM_TOKENS       9

void smart_aliases(DESCRIPTOR_DATA *d, char *subst, char *target)
{
    char *command, *arg[NUM_TOKENS];
    char buf[MAX_INPUT_LENGTH];
    char tmp[2];
    CHAR_DATA *ch;
    int i, j;

    ch = d->original ? d->original : d->character;
    
    strcpy(buf, target);
    arg[0] = strtok(target, " ");
    i = 0;
    while (arg[i] != NULL)
    	arg[i++] = strtok(NULL, " ");
    
    command = strtok(subst, ";");
    while (command != NULL)
    {
	for (i = 1; i < 10; i++)
	    if (arg[i] != NULL)
	    {
		sprintf(tmp, "$%d", i);
		string_replace(command, tmp, arg[i]);
	    }
	string_replace(command, "$*", buf);
	
	interpret(d->character, command);

	command = strtok(NULL, ";");
    }
    
    tail_chain();
}
*/
/* does aliasing and other fun stuff */
void substitute_alias(DESCRIPTOR_DATA *d, char *argument)
{
    CHAR_DATA *ch;
    char buf[MAX_STRING_LENGTH], prefix[MAX_INPUT_LENGTH], name[MAX_INPUT_LENGTH];
    char *point;
    int alias;
    
    if ((ch = CH(d)) == NULL)
      return;

    /* check for prefix */
    if (ch->prefix[0] != '\0' && str_prefix("prefix", argument) && str_prefix("префикс", argument))
    {
	if (strlen(ch->prefix) + strlen(argument) > MAX_INPUT_LENGTH - 2)
	    send_to_char("Слишком длинная строка, префикс не обработан.\r\n", ch);
	else
	{
	    sprintf(prefix, "%s %s", ch->prefix, argument);
	    argument = prefix;
	}
    }

    one_argument(argument, name);

/*    for (alias = 0; cmd_table[alias].name[0] != '\0'; alias++)
        if (!str_cmp(cmd_table[alias].name, name))
        {
	    send_to_char("Извини, это слово зарезервировано.\n\r", ch);
	    return;
        } */


    if (IS_NPC(ch) || ch->pcdata->alias[0] == NULL
	|| !str_prefix("alias", argument) || !str_prefix("una", argument) 
	|| !str_prefix("prefix", argument)
	|| !str_prefix("префикс", argument)) 
    {
	interpret(d->character, argument);
	return;
    }

    strcpy(buf, argument);

    for (alias = 0; alias < MAX_ALIAS; alias++)	 /* go through the aliases */
    {
	if (ch->pcdata->alias[alias] == NULL)
	    break;

	if (!str_prefix(ch->pcdata->alias[alias], argument))
	{
	    point = one_argument(argument, name);
	    if (!strcmp(ch->pcdata->alias[alias], name))
	    {
		buf[0] = '\0';
		strcat(buf, ch->pcdata->alias_sub[alias]);
		if (point[0])
		{
		  strcat(buf, " ");
		  strcat(buf, point);
		}

	        if (strlen(buf) > MAX_INPUT_LENGTH - 1)
	        {
		    send_to_char(
			"Подстановка слишком длинная. Она будет обрезана.\r\n", ch);
		    buf[MAX_INPUT_LENGTH -1] = '\0';
	        }
		
		/* XXX smart_aliases(d, buf, point); XXX */
		break;
	    }
	}
    }

    interpret(d->character, buf);
}

void do_alia(CHAR_DATA *ch, char *argument)
{
    send_to_char("Ты должен ввести эту команду полностью.\n\r", ch);
    return;
}

void do_alias(CHAR_DATA *ch, char *argument)
{
    CHAR_DATA *rch;
    char arg[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    int pos;

    smash_tilde(argument);

    if (ch->desc == NULL)
	rch = ch;
    else
	rch = ch->desc->original ? ch->desc->original : ch;

    if (IS_NPC(rch))
	return;

    argument = one_argument(argument, arg);
    

    if (arg[0] == '\0')
    {

	if (rch->pcdata->alias[0] == NULL)
	{
	    send_to_char("У тебя нет алиасов.\n\r", ch);
	    return;
	}
	send_to_char("Твои текущие алиасы:\n\r", ch);

	for (pos = 0; pos < MAX_ALIAS; pos++)
	{
	    if (rch->pcdata->alias[pos] == NULL
	    ||	rch->pcdata->alias_sub[pos] == NULL)
		break;

	    sprintf(buf, "    %s:  %s\n\r", rch->pcdata->alias[pos],
		    rch->pcdata->alias_sub[pos]);
	    send_to_char(buf, ch);
	}
	return;
    }

    for (pos = 0; cmd_table[pos].name[0] != '\0'; pos++)
        if (!str_cmp(cmd_table[pos].name, arg))
        {
	    send_to_char("Извини, это слово зарезервировано.\n\r", ch);
	    return;
        }

    if (strchr(arg, ' ') || strchr(arg, '"') || strchr(arg, '\'')) 
    {
        send_to_char("Псевдоним не должен содержать пробелов, слэшей, одинарных и двойных кавычек.\n\r", ch);
        return;
    }

    if (argument[0] == '\0')
    {
	for (pos = 0; pos < MAX_ALIAS; pos++)
	{
	    if (rch->pcdata->alias[pos] == NULL
	    ||	rch->pcdata->alias_sub[pos] == NULL)
		break;

	    if (!str_cmp(arg, rch->pcdata->alias[pos]))
	    {
		sprintf(buf, "%s указывает на '%s'.\n\r", rch->pcdata->alias[pos],
			rch->pcdata->alias_sub[pos]);
		send_to_char(buf, ch);
		return;
	    }
	}

	send_to_char("Этот алиас не определен.\n\r", ch);
	return;
    }

    if (!str_prefix(argument, "delete") || !str_prefix(argument, "prefix"))
    {
	send_to_char("Это не может быть сделано!\n\r", ch);
	return;
    }

    for (pos = 0; pos < MAX_ALIAS; pos++)
    {
	if (rch->pcdata->alias[pos] == NULL)
	    break;

	if (!str_cmp(arg, rch->pcdata->alias[pos])) /* redefine an alias */
	{
	    free_string(rch->pcdata->alias_sub[pos]);
	    rch->pcdata->alias_sub[pos] = str_dup(argument);
	    sprintf(buf, "%s теперь указывает на '%s'.\n\r", arg, argument);
	    send_to_char(buf, ch);
	    return;
	}
     }

     if (pos >= MAX_ALIAS)
     {
	send_to_char("Извини, ты достиг лимита алиасов.\n\r", ch);
	return;
     }
  
     /* make a new alias */
     rch->pcdata->alias[pos]		= str_dup(arg);
     rch->pcdata->alias_sub[pos]	= str_dup(argument);
     sprintf(buf, "%s теперь указывает на '%s'.\n\r", arg, argument);
     send_to_char(buf, ch);
}


void do_unalias(CHAR_DATA *ch, char *argument)
{
    CHAR_DATA *rch;
    char arg[MAX_INPUT_LENGTH];
    int pos;
    bool found = FALSE;
 
    if (ch->desc == NULL)
	rch = ch;
    else
	rch = ch->desc->original ? ch->desc->original : ch;
 
    if (IS_NPC(rch))
	return;
 
    argument = one_argument(argument, arg);

    if (arg[0] == '\0')
    {
	send_to_char("Unalias what?\n\r", ch);
	return;
    }

    for (pos = 0; pos < MAX_ALIAS; pos++)
    {
	if (rch->pcdata->alias[pos] == NULL)
	    break;

	if (found)
	{
	    rch->pcdata->alias[pos-1]		= rch->pcdata->alias[pos];
	    rch->pcdata->alias_sub[pos-1]	= rch->pcdata->alias_sub[pos];
	    rch->pcdata->alias[pos]		= NULL;
	    rch->pcdata->alias_sub[pos]		= NULL;
	    continue;
	}

	if(!strcmp(arg, rch->pcdata->alias[pos]))
	{
	    send_to_char("Алиас удален.\n\r", ch);
	    free_string(rch->pcdata->alias[pos]);
	    free_string(rch->pcdata->alias_sub[pos]);
	    rch->pcdata->alias[pos] = NULL;
	    rch->pcdata->alias_sub[pos] = NULL;
	    found = TRUE;
	}
    }

    if (!found)
	send_to_char("Таких алиасов нет.\n\r", ch);
}
/* charset=cp1251 */
