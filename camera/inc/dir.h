#ifndef __DIR_H
#define __DIR_H

#include <stdio.h>
#include <sys/types.h>
#include <dirent.h>
#include <string.h>


//º¯ÊıÉùÃ÷
int show_dir(char *dirpath, char *filename, char (*buf)[256], int filenum);

#endif