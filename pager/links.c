// SPDX-License-Identifier: GPL-2.0-or-later
// Only autoview output can create links. Use the per-process attachment
// marker to distinguish these records from arbitrary bytes in the mail.
#include "config.h"
#include <stdio.h>
#include <string.h>
#include "mutt/lib.h"
#include "links.h"
#include "private_data.h"

#define LINK_MAX_BYTES 8192
#define LINK_MAX_COUNT 4096

// Never replay input escape sequences, parameters, or terminal-supplied IDs.
// Chawan encodes non-ASCII URL bytes. Reject controls and shell delimiters
// that aren't valid literal URL characters.
static bool web_url(const char *s, size_t len)
{
  if ((len > LINK_MAX_BYTES) || (len < 8))
    return false;
  size_t prefix = 0;
  if (strncmp(s, "https://", 8) == 0)
    prefix = 8;
  else if (strncmp(s, "http://", 7) == 0)
    prefix = 7;
  if (!prefix || (len <= prefix) || strchr("/?#", s[prefix]))
    return false;
  for (size_t i = prefix; i < len; i++)
  {
    unsigned char ch = s[i];
    if ((ch <= 0x20) || (ch >= 0x7f) || strchr("\\\"<>", ch))
      return false;
  }
  return true;
}

// With out == NULL strip OSC 8 in place (quoted text, disabled option).
// Otherwise emit only canonical, marked opens and closes for the internal pager.
void pager_link_filter(char *line, FILE *out)
{
  char *dst = line;
  char *p = line;
  while (*p)
  {
    if (strncmp(p, "\033]8;", 4) != 0)
    {
      *dst++ = *p++;
      continue;
    }
    p += 4;
    char *end = p;
    while (*end && (*end != '\n') && (*end != '\a') && (*end != '\033'))
      end++;
    const bool st = (*end == '\033') && (end[1] == '\\');
    const bool complete = st || (*end == '\a');
    char *sep = memchr(p, ';', end - p);
    if (out)
    {
      fwrite(line, 1, dst - line, out);
      dst = line;
      fputs(state_attachment_marker(), out);
      fputs("\033]8;;", out);
      if (complete && sep && web_url(sep + 1, end - sep - 1))
        fwrite(sep + 1, 1, end - sep - 1, out);
      fputc('\a', out);
    }
    p = end + (st ? 2 : (complete ? 1 : 0));
  }
  *dst = '\0';
  if (out)
    fputs(line, out);
}

void pager_links_free(struct PagerPrivateData *priv)
{
  for (size_t i = 0; i < priv->link_count; i++)
    FREE(&priv->links[i].url);
  FREE(&priv->links);
  priv->link_count = 0;
}

// Remove markers before layout so normal wrapping, searching and colour
// matching all use precisely the same offsets, even after a resize.
void pager_links_load(struct PagerPrivateData *priv)
{
  char marker[280];
  int mlen = snprintf(marker, sizeof(marker), "%s\033]8;;", state_attachment_marker());
  FILE *clean = NULL;
  off_t offset = 0;
  struct PagerLink *active = NULL;
  char *line = NULL;
  size_t size = 0;
  ssize_t n;
  while ((n = getline(&line, &size, priv->fp)) != -1)
  {
    char *p = line;
    char *hit = strstr(p, marker);
    if (!clean && !hit)
    {
      offset += n;
      continue;
    }
    if (!clean)
    {
      clean = tmpfile();
      if (!clean)
        goto fail;
      rewind(priv->fp);
      mutt_file_copy_bytes(priv->fp, clean, offset);
      if ((ftello(clean) != offset) || (fseeko(priv->fp, offset + n, SEEK_SET) != 0))
        goto fail;
    }
    while (hit)
    {
      char *url = hit + mlen;
      char *end = strchr(url, '\a');
      if (!end)
        break;
      offset += fwrite(p, 1, hit - p, clean);
      if (active)
      {
        active->last = offset;
        active = NULL;
      }
      if ((priv->link_count < LINK_MAX_COUNT) && web_url(url, end - url))
      {
        if ((priv->link_count % 32) == 0)
          MUTT_MEM_REALLOC(&priv->links, priv->link_count + 32, struct PagerLink);
        active = &priv->links[priv->link_count++];
        active->first = offset;
        active->last = offset;
        active->id = priv->link_count;
        active->url = mutt_strn_dup(url, end - url);
      }
      p = end + 1;
      hit = strstr(p, marker);
    }
    offset += fwrite(p, 1, line + n - p, clean);
  }
  if (!clean || ferror(priv->fp) || ferror(clean) || (fflush(clean) != 0))
    goto fail;
  if (active) // Never extend an unclosed link to the rest of a message
  {
    FREE(&active->url);
    priv->link_count--;
  }
  mutt_file_fclose(&priv->fp);
  priv->fp = clean;
  priv->st.st_size = offset;
  rewind(priv->fp);
  FREE(&line);
  return;

fail:
  FREE(&line);
  if (clean)
    mutt_file_fclose(&clean);
  pager_links_free(priv);
  rewind(priv->fp);
}

size_t pager_link_find(const struct PagerPrivateData *priv, off_t offset)
{
  size_t low = 0, high = priv->link_count;
  while (low < high)
  {
    size_t mid = low + ((high - low) / 2);
    if (priv->links[mid].last <= offset)
      low = mid + 1;
    else
      high = mid;
  }
  return low;
}
