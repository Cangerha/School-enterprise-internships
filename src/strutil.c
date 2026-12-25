#include "strutil.h"
#include <string.h>

int Str_NaturalCompare(const char *a,const char *b)
{
    while(*a != '\0' && *b != '\0')
    {
        if(*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9')
        {
            //跳过前导零后比较数字位数与内容
            const char *pa = a;
            const char *pb = b;
            while(*pa == '0')
            {
                pa++;
            }
            while(*pb == '0')
            {
                pb++;
            }
            const char *sa = pa;
            const char *sb = pb;
            while(*pa >= '0' && *pa <= '9')
            {
                pa++;
            }
            while(*pb >= '0' && *pb <= '9')
            {
                pb++;
            }
            int la = (int)(pa - sa);
            int lb = (int)(pb - sb);
            if(la != lb)
            {
                return la < lb ? -1 : 1;
            }
            int cmp = strncmp(sa,sb,la);
            if(cmp != 0)
            {
                return cmp < 0 ? -1 : 1;
            }
            a = pa;
            b = pb;
            continue;
        }

        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;
        if(ca != cb)
        {
            return ca < cb ? -1 : 1;
        }
        a++;
        b++;
    }
    if(*a != '\0')
    {
        return 1;
    }
    if(*b != '\0')
    {
        return -1;
    }
    return 0;
}
