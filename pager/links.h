// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MUTT_PAGER_LINKS_H
#define MUTT_PAGER_LINKS_H
#include <stdbool.h>
#include <stdio.h>

struct PagerPrivateData;
struct PagerLink
{
  off_t first, last; // Half-open byte offsets in the clean pager file
  unsigned int id;
  char *url;
};

void pager_link_filter(char *line, FILE *out);
void pager_links_load(struct PagerPrivateData *priv);
void pager_links_free(struct PagerPrivateData *priv);
size_t pager_link_find(const struct PagerPrivateData *priv, off_t offset);
#endif
