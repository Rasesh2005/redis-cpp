#pragma once
#include <string>
#include <random>
#include <new>
#include <cstdlib>

#ifndef ZSL_MAXLEVEL
#define ZSL_MAXLEVEL 32
#endif

#ifndef ZSL_P
#define ZSL_P 0.25
#endif

struct SkipListLevel {
    struct SkipListNode* forward;
    unsigned int span;
};

struct SkipListNode {
    std::string member;
    double score;
    struct SkipListNode* backward;
    SkipListLevel level[];
};

struct SkipList {
    struct SkipListNode *header, *tail;
    unsigned long length;
    int level;
};

inline SkipListNode* zslCreateNode(int level, double score, std::string member) {
    void* ptr = malloc(sizeof(SkipListNode) + level * sizeof(SkipListLevel));
    auto* zn = new (ptr) SkipListNode();
    zn->score = score;
    zn->member = std::move(member);
    zn->backward = nullptr;
    for (int i = 0; i < level; i++) {
        zn->level[i].forward = nullptr;
        zn->level[i].span = 0;
    }
    return zn;
}

inline SkipList* zslCreate() {
    auto* zsl = new SkipList();
    zsl->level = 1;
    zsl->length = 0;
    zsl->header = zslCreateNode(ZSL_MAXLEVEL, 0, "");
    for (int i = 0; i < ZSL_MAXLEVEL; i++) {
        zsl->header->level[i].forward = nullptr;
        zsl->header->level[i].span = 0;
    }
    zsl->header->backward = nullptr;
    zsl->tail = nullptr;
    return zsl;
}

inline int zslRandomLevel() {
    static std::mt19937 gen(std::random_device{}());
    static std::uniform_real_distribution<float> dis(0.0, 1.0);
    int level = 1;
    while (dis(gen) < ZSL_P && level < ZSL_MAXLEVEL)
        level++;
    return level;
}

inline SkipListNode* zslInsert(SkipList* zsl, double score, std::string member) {
    SkipListNode* update[ZSL_MAXLEVEL];
    unsigned int rank[ZSL_MAXLEVEL];
    SkipListNode* x = zsl->header;

    for (int i = zsl->level - 1; i >= 0; i--) {
        rank[i] = (i == (zsl->level - 1)) ? 0 : rank[i + 1];
        while (x->level[i].forward &&
               (x->level[i].forward->score < score ||
                (x->level[i].forward->score == score && x->level[i].forward->member < member))) {
            rank[i] += x->level[i].span;
            x = x->level[i].forward;
        }
        update[i] = x;
    }

    int level = zslRandomLevel();
    if (level > zsl->level) {
        for (int i = zsl->level; i < level; i++) {
            rank[i] = 0;
            update[i] = zsl->header;
            update[i]->level[i].span = zsl->length;
        }
        zsl->level = level;
    }

    x = zslCreateNode(level, score, member);
    for (int i = 0; i < level; i++) {
        x->level[i].forward = update[i]->level[i].forward;
        update[i]->level[i].forward = x;

        x->level[i].span = update[i]->level[i].span - (rank[0] - rank[i]);
        update[i]->level[i].span = (rank[0] - rank[i]) + 1;
    }

    /* Add span for high levels not reached */
    for (int i = level; i < zsl->level; i++) {
        update[i]->level[i].span++;
    }

    x->backward = (update[0] == zsl->header) ? nullptr : update[0];
    if (x->level[0].forward)
        x->level[0].forward->backward = x;
    else
        zsl->tail = x;
    zsl->length++;
    return x;
}

inline void zslDeleteNode(SkipList* zsl, SkipListNode* x, SkipListNode** update) {
    for (int i = 0; i < zsl->level; i++) {
        if (update[i]->level[i].forward == x) {
            update[i]->level[i].span += x->level[i].span - 1;
            update[i]->level[i].forward = x->level[i].forward;
        } else {
            update[i]->level[i].span -= 1;
        }
    }
    if (x->level[0].forward) {
        x->level[0].forward->backward = x->backward;
    } else {
        zsl->tail = x->backward;
    }
    while (zsl->level > 1 && zsl->header->level[zsl->level - 1].forward == nullptr)
        zsl->level--;
    zsl->length--;
}

inline int zslDelete(SkipList* zsl, double score, std::string member) {
    SkipListNode* update[ZSL_MAXLEVEL];
    SkipListNode* x = zsl->header;

    for (int i = zsl->level - 1; i >= 0; i--) {
        while (x->level[i].forward &&
               (x->level[i].forward->score < score ||
                (x->level[i].forward->score == score && x->level[i].forward->member < member))) {
            x = x->level[i].forward;
        }
        update[i] = x;
    }

    x = x->level[0].forward;
    if (x && score == x->score && x->member == member) {
        zslDeleteNode(zsl, x, update);
        x->~SkipListNode();
        free(x);
        return 1;
    }
    return 0; // Not found
}

inline unsigned long zslGetRank(SkipList* zsl, double score, std::string member) {
    SkipListNode* x = zsl->header;
    unsigned long rank = 0;

    for (int i = zsl->level - 1; i >= 0; i--) {
        while (x->level[i].forward &&
               (x->level[i].forward->score < score ||
                (x->level[i].forward->score == score && x->level[i].forward->member <= member))) {
            rank += x->level[i].span;
            x = x->level[i].forward;
        }
        if (x->member == member) return rank;
    }
    return 0;
}

inline SkipListNode* zslGetElementByRank(SkipList* zsl, unsigned long rank) {
    SkipListNode* x = zsl->header;
    unsigned long traversed = 0;

    for (int i = zsl->level - 1; i >= 0; i--) {
        while (x->level[i].forward && (traversed + x->level[i].span) <= rank) {
            traversed += x->level[i].span;
            x = x->level[i].forward;
        }
        if (traversed == rank) return x;
    }
    return nullptr;
}
