#include <os/list.h>

static void link_nodes(list_node_t *prev, list_node_t *next) {
    if (prev) prev->next = next;
    if (next) next->prev = prev;
}

void list_push_back(list_head_t *list_head, list_node_t *node) {
    link_nodes(list_head->prev, node);
    link_nodes(node, list_head);
}

void list_del_node(list_node_t *node) {
    link_nodes(node->prev, node->next);
}

bool list_is_empty(list_head_t *list_head) {
    return list_head->next == list_head;
}