#ifndef _BROWSER_DOM_H
#define _BROWSER_DOM_H

#include <stdint.h>

#define DOM_MAX_CHILDREN    64
#define DOM_MAX_TAG         16
#define DOM_MAX_TEXT         512
#define DOM_MAX_ATTR_NAME   32
#define DOM_MAX_ATTR_VAL    128
#define DOM_MAX_ATTRS       8
#define DOM_MAX_NODES       512

#define DOM_NODE_ELEMENT    1
#define DOM_NODE_TEXT       2

#define TAG_UNKNOWN     0
#define TAG_HTML        1
#define TAG_HEAD        2
#define TAG_BODY        3
#define TAG_TITLE       4
#define TAG_P           5
#define TAG_DIV         6
#define TAG_SPAN        7
#define TAG_H1          8
#define TAG_H2          9
#define TAG_H3          10
#define TAG_H4          11
#define TAG_H5          12
#define TAG_H6          13
#define TAG_A           14
#define TAG_UL          15
#define TAG_OL          16
#define TAG_LI          17
#define TAG_BR          18
#define TAG_HR          19
#define TAG_B           20
#define TAG_STRONG      21
#define TAG_I           22
#define TAG_EM          23
#define TAG_U           24
#define TAG_PRE         25
#define TAG_CODE        26
#define TAG_BLOCKQUOTE  27
#define TAG_IMG         28
#define TAG_TABLE       29
#define TAG_TR          30
#define TAG_TD          31
#define TAG_TH          32
#define TAG_META        33
#define TAG_LINK        34
#define TAG_STYLE       35
#define TAG_SCRIPT      36
#define TAG_INPUT       37
#define TAG_BUTTON      38
#define TAG_FORM        39
#define TAG_HEADER      40
#define TAG_FOOTER      41
#define TAG_NAV         42
#define TAG_MAIN        43
#define TAG_SECTION     44
#define TAG_ARTICLE     45

typedef struct {
    char name[DOM_MAX_ATTR_NAME];
    char value[DOM_MAX_ATTR_VAL];
} dom_attr_t;

typedef struct dom_node {
    uint8_t type;
    uint8_t tag_id;
    char tag[DOM_MAX_TAG];
    char text[DOM_MAX_TEXT];

    dom_attr_t attrs[DOM_MAX_ATTRS];
    int attr_count;

    struct dom_node *parent;
    struct dom_node *children[DOM_MAX_CHILDREN];
    int child_count;
} dom_node_t;

typedef struct {
    dom_node_t nodes[DOM_MAX_NODES];
    int node_count;
    dom_node_t *root;
    char title[128];
} dom_document_t;

dom_node_t *dom_alloc_node(dom_document_t *doc);
dom_node_t *dom_create_element(dom_document_t *doc, const char *tag);
dom_node_t *dom_create_text(dom_document_t *doc, const char *text);
void dom_append_child(dom_node_t *parent, dom_node_t *child);

const char *dom_get_attr(dom_node_t *node, const char *name);

void dom_set_attr(dom_node_t *node, const char *name, const char *value);
uint8_t dom_tag_id(const char *tag);
int dom_is_void_tag(uint8_t tag_id);
int dom_is_block_tag(uint8_t tag_id);
void dom_init(dom_document_t *doc);

#endif
