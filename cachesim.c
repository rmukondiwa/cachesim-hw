#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>

// C doesn't separate "characters" from "bytes." To clarify what's a string
// (i.e. ASCII bytes that can be printed) and what's just an array of bytes,
// we define a new "byte" type, which internally is just an (unsigned) char.
typedef unsigned char byte;

// Struct describing an access from the trace file. Returned by `traceNextAccess`.
typedef struct {
    bool isStore;
    int address;
    int accessSize;
    byte data[8];
} cacheAccess;

typedef struct{
    bool valid;
    bool dirty;
    int tag;
    byte *data; // Dynamically allocating based on the size of block
} CacheBlock;

typedef struct {
    CacheBlock *blocks;
    int fifoI;
} CacheSet;

typedef struct {
    CacheSet *sets;
    int numSets;
    int associativity;
} Cache;

// The trace file being read. Set by `traceInit`.
FILE * traceFile = NULL;

// The last line read from the trace file. Shouldn't need to access directly,
// this is used internally by `traceFinished` and `traceNextAccess`.
char traceLineBuffer[64] = {0};

CacheBlock** cache = NULL;
int* fifoCounters = NULL;
int blockSize = 0;
int numSets = 0;
int associativity = 0;
byte memory[1 << 24] = {0}; //16MB memory

//Functions
void initializeCache(int cacheSizeKB, int associativity, int blockSize, Cache **cache);
void freeCache(Cache *cache);
typedef unsigned char byte;
byte* initializeMemory(int addressSpaceSize);
void processLoad (Cache *cache, byte *memory, int address, int accessSize);
void processStore(Cache *cache, byte *memory, int address, int accessSize, byte *data);

/**
 * Opens a trace file, given its name. Must be called before `traceNextAccess`,
 * which will begin reading from this file.
 * @param filename: the name of the trace file to open
 */
void traceInit(char * filename) {
    assert(traceFile == NULL); // Must not initialize more than once
    assert(filename != NULL); // Filename must be set.
    traceFile = fopen(filename, "r");
    if (!traceFile) {
        fprintf(stderr, "Failed to open trace file: %s\n", filename);
        exit(EXIT_FAILURE);
    }
}

/**
 * Checks if we've already read all accesses from the trace file.
 * @return true if the trace file is complete, false if there's more to read.
 */
bool traceFinished() {
    assert(traceFile != NULL); // Must have initialized the file with `traceInit`
    if (traceLineBuffer[0]) {
        // If there's a line buffered, it can be read.
        return false;
    }
    // Otherwise, read a new line into the buffer, and return `true` if the read fails.
    return fgets(traceLineBuffer, 64, traceFile) == NULL;
}

/**
 * Read the next access in the trace. Errors if `traceFinished() == true`.
 * @return The access as a `cacheAccess` struct.
 */
cacheAccess traceNextAccess() {
    // Error if the trace is finished. This will also populate the line buffer,
    // if it's not already full.
    assert(!traceFinished());
    char accessType[16];
    cacheAccess result;
    int charsRead;
    sscanf(traceLineBuffer, "%15s 0x%x %d %n", accessType, &result.address, &result.accessSize, &charsRead);

    // Check access type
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
        exit(1);
    }

    // Zero line buffer to stop future accesses
    memset(traceLineBuffer, 0, sizeof(traceLineBuffer));
    return result;
}

// Your code goes here, including an `int main` method.

int main() {
    int addressSpaceSize = 16 * 1024 * 1024; // 16 MB address space
    byte* memory = (byte*)initializeMemory(addressSpaceSize);

    int cacheSizeKB = 16; // 16 KB cache
    int associativity = 4;
    int blockSize = 32;
    
    Cache *cache = NULL;
    initializeCache(cacheSizeKB, associativity, blockSize, &cache);

    // Example stores
    byte data1[4] = {0x12, 0x34, 0x56, 0x78};
    processStore(cache, memory, 0x1234, 4, data1); // Miss, write-allocate
    processStore(cache, memory, 0x1234, 4, data1); // Hit

    byte data2[8] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x11, 0x22};
    processStore(cache, memory, 0x5678, 8, data2); // Miss, write-allocate

    // Clean up
    freeCache(cache);
    free(memory);

    return 0;
}

void initializeCache(int cacheSize, int associativity, int blockSize, Cache **cache)
{
    //Converting cacheSize to bytes
    int cacheSizeBytes = cacheSize * 1024;
    int numBlocks = cacheSizeBytes / blockSize;
    int numSets = numBlocks / associativity;

    //Allocating memory for Cache Structure
    *cache = (Cache *)malloc(sizeof(Cache));
    (*cache)->numSets = numSets;
    (*cache)->associativity = associativity;

    //Allocating memory for sets
    (*cache)->sets = (CacheSet *)malloc(numSets * sizeof(CacheSet));

    for (int i = 0; i < numSets; i++)
    {
        //Allocating memory for blocks in each set
        (*cache)->sets[i].blocks = (CacheBlock *)malloc(associativity * sizeof(CacheBlock));
        (*cache)->sets[i].fifoI = 0;

        for (int j = 0; j < associativity; j++) {
            // Initialize each block
            (*cache)->sets[i].blocks[j].valid = false;
            (*cache)->sets[i].blocks[j].dirty = false;
            (*cache)->sets[i].blocks[j].tag = 0;
            (*cache)->sets[i].blocks[j].data = (byte *)malloc(blockSize * sizeof(byte));
            memset((*cache)->sets[i].blocks[j].data, 0, blockSize);
    }
    }
}

void freeCache (Cache *cache)
{
    for (int i = 0; i < cache->numSets; i++) {
        for (int j = 0; j < cache->associativity; j++) {
            free(cache->sets[i].blocks[j].data); // Free block data
        }
        free(cache->sets[i].blocks); // Free blocks in set
    }
    free(cache->sets); // Free sets array
    free(cache);       // Free cache struct
}

byte* initializeMemory(int addressSpaceSize)
{
    //Allocating memory for the entire address space
    byte* memory = (byte*) malloc(addressSpaceSize * sizeof(byte));
    if (!memory) 
    {
         fprintf(stderr, "Failed to allocate memory\n");
        exit(EXIT_FAILURE);
    }

    // Initialize all memory to zero
    memset(memory, 0, addressSpaceSize);

    return memory;
}

void processLoad (Cache *cache, byte *memory, int address, int accessSize)
{
    int blockSize = 32;
    int numSets = cache->numSets;

    //Decompose address
    int blockOffset = address & (blockSize - 1);
    int setIndex = (address / blockSize) & (numSets - 1);
    int tag = address / (blockSize * numSets);

    CacheSet *set = &cache->sets[setIndex];
    CacheBlock *block = NULL;

    // Check for a cache hit
    for (int i = 0; i < cache->associativity; i++) {
        if (set->blocks[i].valid && set->blocks[i].tag == tag) {
            block = &set->blocks[i];
            printf("load 0x%x hit\n", address);
            break;
        }
    }

    // Cache miss handling
    if (!block) {
        printf("load 0x%x miss\n", address);

        // Find a block to evict using FIFO
        int evictIndex = set->fifoI;
        CacheBlock *evictBlock = &set->blocks[evictIndex];

        // Write back if dirty
        if (evictBlock->valid && evictBlock->dirty) {
            int evictAddress = (evictBlock->tag * numSets + setIndex) * blockSize;
            memcpy(&memory[evictAddress], evictBlock->data, blockSize);
            printf("replacement 0x%x dirty\n", evictAddress);
        } else if (evictBlock->valid) {
            int evictAddress = (evictBlock->tag * numSets + setIndex) * blockSize;
            printf("replacement 0x%x clean\n", evictAddress);
        }

        // Load new block from memory
        evictBlock->valid = true;
        evictBlock->dirty = false;
        evictBlock->tag = tag;
        memcpy(evictBlock->data, &memory[address - blockOffset], blockSize);

        // Update FIFO index
        set->fifoI = (set->fifoI + 1) % cache->associativity;

        // Use the new block
        block = evictBlock;
    }

    // Extract requested data
    byte result[8] = {0};
    memcpy(result, block->data + blockOffset, accessSize);

    // Print loaded value
    printf("loaded value: ");
    for (int i = 0; i < accessSize; i++) {
        printf("%02x", result[i]);
    }
    printf("\n");
}
void processStore(Cache *cache, byte *memory, int address, int accessSize, byte *data)
{
    int blockSize = 32; // Example, replace with actual value
    int numSets = cache->numSets;

    // Decompose address
    int blockOffset = address & (blockSize - 1);
    int setIndex = (address / blockSize) & (numSets - 1);
    int tag = address / (blockSize * numSets);

    CacheSet *set = &cache->sets[setIndex];
    CacheBlock *block = NULL;

    // Check for a cache hit
    for (int i = 0; i < cache->associativity; i++) {
        if (set->blocks[i].valid && set->blocks[i].tag == tag) {
            block = &set->blocks[i];
            printf("store 0x%x hit\n", address);
            break;
        }
    }

    // Cache miss handling
    if (!block) {
        printf("store 0x%x miss\n", address);

        // Find a block to evict using FIFO
        int evictIndex = set->fifoI;
        CacheBlock *evictBlock = &set->blocks[evictIndex];

        // Write back if dirty
        if (evictBlock->valid && evictBlock->dirty) {
            int evictAddress = (evictBlock->tag * numSets + setIndex) * blockSize;
            memcpy(&memory[evictAddress], evictBlock->data, blockSize);
            printf("replacement 0x%x dirty\n", evictAddress);
        } else if (evictBlock->valid) {
            int evictAddress = (evictBlock->tag * numSets + setIndex) * blockSize;
            printf("replacement 0x%x clean\n", evictAddress);
        }

        // Load new block from memory
        evictBlock->valid = true;
        evictBlock->dirty = false;
        evictBlock->tag = tag;
        memcpy(evictBlock->data, &memory[address - blockOffset], blockSize);

        // Update FIFO index
        set->fifoI = (set->fifoI + 1) % cache->associativity;

        // Use the new block
        block = evictBlock;
    }

    // Write data to cache and mark as dirty
    memcpy(block->data + blockOffset, data, accessSize);
    block->dirty = true;
}
