/* compat.c -- hobicom: 組み込まなかった部分の代わり */
#include <string.h>
#include "doomtype.h"
#include "sha1.h"

/* DeHackEd (deh_*.c) は FEATURE_DEHACKED を切っていて入れていない。ネットワークの接続で読み込んだ DeHackEd の
 * 照合に使う (src/heretic/d_net.c)。何も読み込んでいないので 0 */
void DEH_Checksum(sha1_digest_t digest)
{
    memset(digest, 0, sizeof(sha1_digest_t));
}
