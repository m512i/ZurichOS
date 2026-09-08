#include <browser/dom.h>
#include <string.h>

/* Tag name → ID lookup table */
static const struct { const char *name; uint8_t id; } tag_table[] = {
    {"html",       TAG_HTML},
    {"head",       TAG_HEAD},
    {"body",       TAG_BODY},
    {"title",      TAG_TITLE},
    {"p",          TAG_P},
    {"div",        TAG_DIV},
    {"span",       TAG_SPAN},
    {"h1",         TAG_H1},
    {"h2",         TAG_H2},
    {"h3",         TAG_H3},
    {"h4",         TAG_H4},
    {"h5",         TAG_H5},
    {"h6",         TAG_H6},
    {"a",          TAG_A},
    {"ul",         TAG_UL},
    {"ol",         TAG_OL},
    {"li",         TAG_LI},
    {"br",         TAG_BR},
    {"hr",         TAG_HR},
    {"b",          TAG_B},
    {"strong",     TAG_STRONG},
    {"i",          TAG_I},
    {"em",         TAG_EM},
    {"u",          TAG_U},
    {"pre",        TAG_PRE},
    {"code",       TAG_CODE},
    {"blockquote", TAG_BLOCKQUOTE},
    {"img",        TAG_IMG},
    {"table",      TAG_TABLE},
    {"tr",         TAG_TR},
    {"td",         TAG_TD},
    {"th",         TAG_TH},
    {"meta",       TAG_META},
    {"link",       TAG_LINK},
    {"style",      TAG_STYLE},
    {"script",     TAG_SCRIPT},
    {"input",      TAG_INPUT},
    {"button",     TAG_BUTTON},
    {"form",       TAG_FORM},
    {"header",     TAG_HEADER},
    {"footer",     TAG_FOOTER},
    {"nav",        TAG_NAV},
    {"main",       TAG_MAIN},
    {"section",    TAG_SECTION},
    {"article",    TAG_ARTICLE},
    {NULL, 0}
};

void dom_init(dom_document_t *doc)
{
    memset(doc, 0, sizeof(dom_document_t));
}

dom_node_t *dom_alloc_node(dom_document_t *doc)
{
    if (doc->node_count >= DOM_MAX_NODES) return NULL;
    dom_node_t *n = &doc->nodes[doc->node_count++];
    memset(n, 0, sizeof(dom_node_t));
    return n;
}

uint8_t dom_tag_id(const char *tag)
{
    char lower[DOM_MAX_TAG];
    int i = 0;
    while (tag[i] && i < DOM_MAX_TAG - 1) {
        char c = tag[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        lower[i] = c;
        i++;
    }
    lower[i] = '\0';

    for (int j = 0; tag_table[j].name != NULL; j++) {
        if (strcmp(lower, tag_table[j].name) == 0)
            return tag_table[j].id;
    }
    return TAG_UNKNOWN;
}

dom_node_t *dom_create_element(dom_document_t *doc, const char *tag)
{
    dom_node_t *n = dom_alloc_node(doc);
    if (!n) return NULL;
    n->type = DOM_NODE_ELEMENT;

    int i = 0;
    while (tag[i] && i < DOM_MAX_TAG - 1) {
        char c = tag[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        n->tag[i] = c;
        i++;
    }
    n->tag[i] = '\0';
    n->tag_id = dom_tag_id(n->tag);
    return n;
}

dom_node_t *dom_create_text(dom_document_t *doc, const char *text)
{
    dom_node_t *n = dom_alloc_node(doc);
    if (!n) return NULL;
    n->type = DOM_NODE_TEXT;
    strncpy(n->text, text, DOM_MAX_TEXT - 1);
    n->text[DOM_MAX_TEXT - 1] = '\0';
    return n;
}

void dom_append_child(dom_node_t *parent, dom_node_t *child)
{
    if (!parent || !child) return;
    if (parent->child_count >= DOM_MAX_CHILDREN) return;
    parent->children[parent->child_count++] = child;
    child->parent = parent;
}

const char *dom_get_attr(dom_node_t *node, const char *name)
{
    if (!node) return NULL;
    for (int i = 0; i < node->attr_count; i++) {
        if (strcmp(node->attrs[i].name, name) == 0)
            return node->attrs[i].value;
    }
    return NULL;
}

void dom_set_attr(dom_node_t *node, const char *name, const char *value)
{
    if (!node || node->attr_count >= DOM_MAX_ATTRS) return;

    for (int i = 0; i < node->attr_count; i++) {
        if (strcmp(node->attrs[i].name, name) == 0) {
            strncpy(node->attrs[i].value, value, DOM_MAX_ATTR_VAL - 1);
            node->attrs[i].value[DOM_MAX_ATTR_VAL - 1] = '\0';
            return;
        }
    }

    dom_attr_t *a = &node->attrs[node->attr_count++];
    strncpy(a->name, name, DOM_MAX_ATTR_NAME - 1);
    a->name[DOM_MAX_ATTR_NAME - 1] = '\0';
    strncpy(a->value, value, DOM_MAX_ATTR_VAL - 1);
    a->value[DOM_MAX_ATTR_VAL - 1] = '\0';
}

int dom_is_void_tag(uint8_t tag_id)
{
    switch (tag_id) {
        case TAG_BR:
        case TAG_HR:
        case TAG_IMG:
        case TAG_INPUT:
        case TAG_META:
        case TAG_LINK:
            return 1;
        default:
            return 0;
    }
}

int dom_is_block_tag(uint8_t tag_id)
{
    switch (tag_id) {
        case TAG_HTML:
        case TAG_HEAD:
        case TAG_BODY:
        case TAG_P:
        case TAG_DIV:
        case TAG_H1: case TAG_H2: case TAG_H3:
        case TAG_H4: case TAG_H5: case TAG_H6:
        case TAG_UL: case TAG_OL: case TAG_LI:
        case TAG_HR:
        case TAG_PRE: case TAG_BLOCKQUOTE:
        case TAG_TABLE: case TAG_TR:
        case TAG_FORM:
        case TAG_HEADER: case TAG_FOOTER:
        case TAG_NAV: case TAG_MAIN:
        case TAG_SECTION: case TAG_ARTICLE:
            return 1;
        default:
            return 0;
    }
}
