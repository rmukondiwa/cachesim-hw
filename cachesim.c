#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>

// C doesn't separate "characters" from "bytes." To clarify what's a string
// (i.e. ASCII bytes that can be printed) and what's just an array of bytes,
// we define a new "byte" type, which internally is just an (unsigned) char.
typedef unsigned char byte;

// Struct describing an access from the trace file. Returned by traceNextAccess.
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

// The trace file being read. Set by traceInit.
FILE * traceFile = NULL;

// The last line read from the trace file. Shouldn't need to access directly,
// this is used internally by traceFinished and traceNextAccess.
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
CacheBlock* findCacheBlock(Cache *cache, int address, int blockSize);
CacheBlock* evictCacheBlock(Cache *cache, byte *memory, int setIndex, int blockSize);
CacheBlock* updateCache(Cache *cache, byte *memory, int address, int blockSize, byte *data, int accessSize, bool isStore);
int log2(int n);
int extractBits(int value, int start, int count);

/**
 * Opens a trace file, given its name. Must be called before traceNextAccess,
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
    assert(traceFile != NULL); // Must have initialized the file with traceInit
    if (traceLineBuffer[0]) {
        // If there's a line buffered, it can be read.
        return false;
    }
    // Otherwise, read a new line into the buffer, and return true if the read fails.
    return fgets(traceLineBuffer, 64, traceFile) == NULL;
}

/**
 * Read the next access in the trace. Errors if traceFinished() == true.
 * @return The access as a cacheAccess struct.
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

// Your code goes here, including an int main method.

int main(int argc, char *argv[]) {
    if (argc != 5)
    {
        fprintf(stderr, "Usage: ./cachesim <trace-file> <cache-size-kB> <associativity> <block-size>\n");
        return EXIT_FAILURE;
    }

    // Parse command-line arguments
    char *traceFile = argv[1];
    int cacheSizeKB = atoi(argv[2]);
    int associativity = atoi(argv[3]);
    int blockSize = atoi(argv[4]);

    // Initialize cache and memory
    Cache *cache = NULL;
    byte *memory = initializeMemory(16 * 1024 * 1024); // 16 MB memory
    initializeCache(cacheSizeKB, associativity, blockSize, &cache);

// Open trace file
    traceInit(traceFile);

    // Process trace file instructions
    while (!traceFinished()) {
        cacheAccess access = traceNextAccess();

        if (access.isStore) {
            processStore(cache, memory, access.address, access.accessSize, access.data);
        } else {
            processLoad(cache, memory, access.address, access.accessSize);
        }
    }

    // Cleanup
    freeCache(cache);
    free(memory);

    return EXIT_SUCCESS;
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

// Calculate offset and index bit lengths
    int blockOffsetBits = log2(blockSize);
    int indexBits = log2(numSets);

    // Decompose the address using extractBits
    int blockOffset = extractBits(address, 0, blockOffsetBits);
    int setIndex = extractBits(address, blockOffsetBits, indexBits);

    // Find the block in the cache
    CacheBlock *block = NULL;
// Find the block in the cache
    block = findCacheBlock(cache, address, blockSize);

    char replacementMessage[64] = ""; // Buffer for replacement message

    if (block) {
        // Cache hit
        printf("load 0x%x hit ", address);

        // Extract and print the requested data
        byte result[8] = {0};
        memcpy(result, block->data + blockOffset, accessSize);
        for (int i = 0; i < accessSize; i++) {
            printf("%02x", result[i]);
        }
        printf("\n");
    } else {
        // Cache miss
        printf("load 0x%x miss ", address);

        // Update cache (load new block)
        CacheBlock *newBlock = updateCache(cache, memory, address, blockSize, NULL, 0, false);

        // Extract and print the requested data from memory
        byte result[8] = {0};
        memcpy(result, &memory[address], accessSize);
        for (int i = 0; i < accessSize; i++) {
            printf("%02x", result[i]);
        }
        printf("\n");
        // Print the replacement message after loaded data
        if (replacementMessage[0] != '\0') {
            printf("%s\n", replacementMessage);
        }
    }
}

void processStore(Cache *cache, byte *memory, int address, int accessSize, byte *data)
{
    int blockSize = 32; // Example, replace with actual value
    int numSets = cache->numSets;

// Calculate offset and index bit lengths
    int blockOffsetBits = log2(blockSize);
    int indexBits = log2(numSets);

    // Decompose the address
    int blockOffset = extractBits(address, 0, blockOffsetBits);
    int setIndex = extractBits(address, blockOffsetBits, indexBits);

    // Find the block in the cache
    CacheBlock *block = findCacheBlock(cache, address, blockSize);

    char replacementMessage[64] = ""; // Buffer for replacement message

    if (block) {
        // Cache hit
        printf("store 0x%x hit\n", address);

        // Update block data
        int blockOffset = address & (blockSize - 1);
        memcpy(block->data + blockOffset, data, accessSize);

        // Mark block as dirty
        block->dirty = true;
    } else {
        // Cache miss
        printf("store 0x%x miss\n", address);

        // Update cache (load new block and write data)
        updateCache(cache, memory, address, blockSize, data, accessSize, true);

        // Print the replacement message after cache update
        if (replacementMessage[0] != '\0') {
            printf("%s\n", replacementMessage);
        }
    }
}

CacheBlock* findCacheBlock(Cache *cache, int address, int blockSize)
{
    int numSets = cache->numSets;

    // Decompose the address
    int blockOffset = address & (blockSize - 1);
    int setIndex = (address / blockSize) & (numSets - 1);
    int tag = address / (blockSize * numSets);

    // Get the set
    CacheSet *set = &cache->sets[setIndex];

    // Search for a matching block
    for (int i = 0; i < cache->associativity; i++) {
        CacheBlock *block = &set->blocks[i];
        if (block->valid && block->tag == tag) {
            return block; // Return the matching block
        }
    }

    // No matching block found
    return NULL;
}

CacheBlock* evictCacheBlock(Cache *cache, byte *memory, int setIndex, int blockSize)
{
    CacheSet *set = &cache->sets[setIndex];

    // Identify the block to evict using FIFO
    int evictIndex = set->fifoI;
    CacheBlock *evictBlock = &set->blocks[evictIndex];

    // If the block is valid, handle eviction
    if (evictBlock->valid) {
        int numSets = cache->numSets;
        int evictAddress = (evictBlock->tag * numSets + setIndex) * blockSize;

        if (evictBlock->dirty) {
            // Write back dirty block to memory
            memcpy(&memory[evictAddress], evictBlock->data, blockSize);
            printf("replacement 0x%x dirty\n", evictAddress);
        } else {
            // Indicate clean block replacement
            printf("replacement 0x%x clean\n", evictAddress);
        }
    }

    // Update FIFO index
    set->fifoI = (set->fifoI + 1 < cache->associativity) ? set->fifoI + 1 : 0;

    // Return the evicted block for reuse
    return evictBlock;
}

CacheBlock* updateCache(Cache *cache, byte *memory, int address, int blockSize, byte *data, int accessSize, bool isStore)
{
    int numSets = cache->numSets;

    // Decompose address
    int blockOffset = address & (blockSize - 1);
    int setIndex = (address / blockSize) & (numSets - 1);
    int tag = address / (blockSize * numSets);

    // Evict a block and reuse it
    CacheBlock *block = evictCacheBlock(cache, memory, setIndex, blockSize);

    // Update block metadata
    block->valid = true;
    block->dirty = isStore;  // Only mark as dirty if this is a store operation
    block->tag = tag;

    // Load the block from memory
    memcpy(block->data, &memory[address - blockOffset], blockSize);

    // If this is a store operation, write the new data into the block
    if (isStore) {
        memcpy(block->data + blockOffset, data, accessSize);
    }

    return block;
}

int log2(int n) {
int r=0;
while (n>>=1) r++;
return r;
}

int extractBits(int value, int start, int count)
{
    return (value >> start) & ((1 << count) - 1);
}