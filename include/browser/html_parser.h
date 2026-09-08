#ifndef _BROWSER_HTML_PARSER_H
#define _BROWSER_HTML_PARSER_H

#include <browser/dom.h>

int html_parse(const char *html, uint32_t length, dom_document_t *doc);

#endif
