#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>

typedef unsigned char byte;

typedef struct {
    bool isStore;
    int address;
    int accessSize;
    byte data[8];
} cacheAccess;

typedef struct {
    bool valid;
    bool dirty;
    int tag;
    int index;
    int offset;
    byte *data;
} CacheBlock;

typedef struct{
    CacheBlock *blocks;
    int fifoI;
} CacheSet;

// Cache structure
typedef struct {
    CacheSet *sets;
    int numSets;
    int associativity;
    int blockSize;
    int offsetBits;
    int indexBits;
    int tagBits;
} Cache;

// Trace file handling variables
FILE *traceFile = NULL;
char traceLineBuffer[64] = {0};

void initializeMemory();
Cache initializeCache(int cacheSizekB, int blockSize, int associativity);
CacheBlock extractAddressInformation(Cache *cache, int address);
void processHit(Cache *cache, CacheSet *set, int hitIndex, cacheAccess access);
void processMiss(Cache *cache, CacheSet *set, int index, cacheAccess access);
int log2(int n);
int evictCache(Cache *cache, CacheSet *set, int index);


/**
 * Initializes the trace file.
 * @param filename The name of the trace file to open.
 */
void traceInit(char *filename) {
    assert(traceFile == NULL); // Must not initialize more than once
    assert(filename != NULL);   // Filename must be set.
    traceFile = fopen(filename, "r");
    if (!traceFile) {
        fprintf(stderr, "Failed to open trace file: %s\n", filename);
        exit(EXIT_FAILURE);
    }
}

/**
 * Checks if the trace file has been fully read.
 * @return true if the trace file is complete, false otherwise.
 */
bool traceFinished() {
    assert(traceFile != NULL); // Must have initialized the file with `traceInit`
    if (traceLineBuffer[0]) {
        // If there's a line buffered, it can be read.
        return false;
    }
    // Otherwise, read a new line into the buffer, and return `true` if the read fails.
    return fgets(traceLineBuffer, sizeof(traceLineBuffer), traceFile) == NULL;
}

/**
 * Reads the next access from the trace file.
 * @return The next cache access as a `cacheAccess` struct.
 */
cacheAccess traceNextAccess() {
    // Ensure the trace is not finished
    assert(!traceFinished());
    char accessType[16];
    cacheAccess result;
    int charsRead;
    sscanf(traceLineBuffer, "%15s 0x%x %d %n", accessType, &result.address, &result.accessSize, &charsRead);

    // Determine access type
    if (strcmp(accessType, "store") == 0) {
        result.isStore = true;

        // Load data bytes
        for (int i = 0; i < result.accessSize; i++) {
            sscanf(traceLineBuffer + charsRead + 2 * i, "%02hhx", &result.data[i]);
        }
    } else if (strcmp(accessType, "load") == 0) {
        result.isStore = false;
    } else {
        fprintf(stderr, "Invalid trace file access type: %s\n", accessType);
        exit(EXIT_FAILURE);
    }

    // Clear the buffer for the next read
    memset(traceLineBuffer, 0, sizeof(traceLineBuffer));
    return result;
}




// Memory array (16MB)
byte memory[1 << 24] = {0};

int main(int argc, char *argv[]) {
    // Validate command line arguments
    if (argc != 5) {
        fprintf(stderr, "Usage: ./cachesim <trace-file> <cache-size-kB> <associativity> <block-size>\n");
        return EXIT_FAILURE;
    }

    // Parse arguments
    const char *traceFile = argv[1];
    int cacheSizekB = atoi(argv[2]);
    int associativity = atoi(argv[3]);
    int blockSize = atoi(argv[4]);

    // Initialize trace file
    traceInit((char *)traceFile);

    // Initialize main memory
    initializeMemory();

    // Initialize cache
    Cache cache = initializeCache(cacheSizekB, blockSize, associativity);

    // Perform cache operations
     while (!traceFinished()) {
        cacheAccess access = traceNextAccess();
        
        // Extract address information
        CacheBlock addrInfo = extractAddressInformation(&cache, access.address);

        CacheSet *set = &cache.sets[addrInfo.index];

        bool hit = false;
        int hitI = -1;

        // Check for a cache hit
        for (int i = 0; i < cache.associativity; i++) {
            if (set->blocks[i].valid && set->blocks[i].tag == addrInfo.tag) {
                hit = true;
                hitI = i;
                break;
            }
        }


        if (hit) {
            // Handle cache hit
            processHit(&cache, set, hitI, access);
        } else {
            // Handle cache miss
            processMiss(&cache, set, addrInfo.index, access);
        }
    }

    return EXIT_SUCCESS;
}

Cache initializeCache(int cacheSizekB, int blockSize, int associativity) {
    Cache cache;
    int cacheSizeBytes = cacheSizekB * 1024;
    int numBlocks = cacheSizeBytes/ blockSize; // Total number of blocks in the cache
    cache.numSets = numBlocks / associativity;

    cache.blockSize = blockSize;
    (cache).associativity = associativity;

    // Calculate bits for tag, index, and offset
    cache.offsetBits = log2(blockSize);
    cache.indexBits = log2(cache.numSets);
    cache.tagBits = 24 - cache.offsetBits - cache.indexBits;

    // Allocate memory for cache sets
    cache.sets = (CacheSet *)malloc(cache.numSets * sizeof(CacheSet));
    if (!cache.sets) {
        fprintf(stderr, "Failed to allocate memory for cache sets.\n");
        exit(EXIT_FAILURE);
    }

    // Initialize each set
    for (int i = 0; i < cache.numSets; i++) {
        // Allocate blocks within the set
        cache.sets[i].blocks = (CacheBlock *)malloc(associativity * sizeof(CacheBlock));
        if (!cache.sets[i].blocks) {
            fprintf(stderr, "Failed to allocate memory for cache blocks.\n");
            exit(EXIT_FAILURE);
        }

        cache.sets[i].fifoI = 0;

        // Initialize each block in the set
        for(int k = 0; k < associativity; k++) {
            (cache).sets[i].blocks[k].valid = false; // Initially invalid
            cache.sets[i].blocks[k].dirty = false;    // Initially clean
            cache.sets[i].blocks[k].tag = 0;          // Tag set to 0
            cache.sets[i].blocks[k].data = (byte *)malloc(blockSize); // Allocate block data
            if (!cache.sets[i].blocks[k].data) {
                fprintf(stderr, "Failed to allocate memory for cache block data.\n");
                exit(EXIT_FAILURE);
            }
        }
    }
    return cache;
}

void initializeMemory() {
    int bytes = 16 * 1024 * 1024;
    byte* memory = (byte *)malloc(bytes); // 16MB
    if (!memory) {
        fprintf(stderr, "Failed to allocate memory array.\n");
        exit(EXIT_FAILURE);
    }
    memset(memory, 0, bytes);
}


int log2(int n) {
    int r = 0;
    while (n >>= 1) r++;
    return r;
}

CacheBlock extractAddressInformation(Cache *cache, int address) {
    CacheBlock info;
    info.offset = address & ((1 << cache->offsetBits) - 1);
    info.index = (address >> cache->offsetBits) & ((1 << cache->indexBits) - 1);
    info.tag = address >> (cache->offsetBits + cache->indexBits);
    return info;
}


void processHit(Cache *cache, CacheSet *set, int hitI, cacheAccess access) {
    const char* action;
    if (access.isStore) {
        action = "store ";
    } else {
        action = "load ";
    }

// Use the temporary variable in the printf statement
    printf("%s 0x%x hit", action, access.address);

    // For load operations, print the loaded data
    if (!access.isStore) {
        byte result[8] = {0};
        CacheBlock *block = &set->blocks[hitI];
        // Extract address information
        // Assuming access.address is the actual address being accessed
        // Since tag and index are already matched, we only need the offset
        int offset = access.address & ((1 << cache->offsetBits) - 1);
        memcpy(result, block->data + offset, access.accessSize);
        
        for (int i = 0; i < access.accessSize; i++) {
            printf("%02x", result[i]);
        }
    }
    printf("\n");

    // For store operations, update the block data and set the dirty bit
    if (access.isStore) {
        CacheBlock *block = &set->blocks[hitI];
        int offset = access.address & ((1 << cache->offsetBits) - 1);
        memcpy(block->data + offset, access.data, access.accessSize);
        block->dirty = true;
    }
}


void processMiss(Cache *cache, CacheSet *set, int index, cacheAccess access) {
    // Evict a block based on FIFO policy
    int evictIndex = evictCache(cache, set, index);
    CacheBlock *evictBlock = &set->blocks[evictIndex];
    
    // Print miss information
    const char* action;
    if (access.isStore) {
        action = "store ";
    } else {
        action = "load ";
    }  
    printf("%s 0x%x miss", action, access.address);
  
    // Load the block from memory
    int evictAddress = access.address & ~(cache->blockSize - 1);
    memcpy(evictBlock->data, memory + evictAddress, cache->blockSize);

    // Update the victim block's metadata
    evictBlock->valid = true;
    evictBlock->dirty = access.isStore;
    evictBlock->tag = access.address >> (cache->offsetBits + cache->indexBits);

    // If it's a store operation, update the block data
    if (access.isStore) {
        int offset = access.address & ((1 << cache->offsetBits) - 1);
        memcpy(evictBlock->data + offset, access.data, access.accessSize);
    }

    // For load operations, print the loaded data
    if (!access.isStore) {
        byte result[8] = {0};
        int offset = access.address & ((1 << cache->offsetBits) - 1);
        memcpy(result, evictBlock->data + offset, access.accessSize);
        
        for (int i = 0; i < access.accessSize; i++) {
            printf("%02x", result[i]);
        }
    }
    printf("\n");
}

int evictCache(Cache *cache, CacheSet *set, int index) {
    // Select victim block using FIFO policy
    int evictIndex = set->fifoI;
    CacheBlock *evictBlock = &set->blocks[evictIndex];
    
    // If victim block is valid, handle replacement
    if (evictBlock->valid) {
        int evictAddress = (evictBlock->tag << (cache->indexBits + cache->offsetBits)) | 
                           (index << cache->offsetBits);
    const char* blockStatus;

    if (evictBlock->dirty) {
        blockStatus = "dirty";
    } else {
        blockStatus = "clean";
    }

    printf("replacement 0x%x %s\n", evictAddress, blockStatus);        
        // If the victim block is dirty, write it back to memory
        if (evictBlock->dirty) {
            memcpy(memory + evictAddress, evictBlock->data, cache->blockSize);
        }
    }

    // Update the FIFO pointer for the set
    set->fifoI = (set->fifoI + 1) & (cache->associativity - 1);
    return evictIndex;
}
