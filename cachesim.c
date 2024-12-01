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
void initialize();
void cleanup();
void decomposeAddress(int address, int* tag, int* index, int* offset);
void processAccess(cacheAccess access);
void handleMiss(cacheAccess access, int tag, int index, int offset);
int log2(int n);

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

int main (int argc, char* argv[]) {
    if (argc!= 5) {
        fprintf(stderr, "Usage: ./cachesim <trace-file> <cache-size-kB> <associativity> <block-size>\n");
        return EXIT_FAILURE;
    }

    //going thru command line arguments to print later
    char* traceFileName = argv[1];
    int cacheSize = atoi(argv[2]); // in Kb
    int associativity = atoi(argv[3]);
    int blockSize = atoi(argv[4]);
    numSets = cacheSize * 1024 / (blockSize * associativity); //calculating number of sets
    if ((numSets & (numSets - 1)) != 0 || (blockSize & (blockSize - 1)) != 0) {
    fprintf(stderr, "numSets and blockSize must be powers of 2\n");
    exit(EXIT_FAILURE);
    }
    traceInit(traceFileName);  //initialzing trace file
    initialize();

    if ((numSets & (numSets - 1)) != 0 || (blockSize & (blockSize - 1)) != 0) {
    fprintf(stderr, "numSets and blockSize must be powers of 2\n");
    exit(EXIT_FAILURE);
    }
    while (!traceFinished()) {
        cacheAccess nextAccess = traceNextAccess();
        processAccess(nextAccess);
        
    }

    cleanup();
    return EXIT_SUCCESS;
}


void initialize()
{
    fifoCounters = (int*)malloc(numSets * sizeof(int));
    if (!fifoCounters) {
    fprintf(stderr, "Failed to allocate memory for FIFO counters\n");
    exit(EXIT_FAILURE);
    }
    memset(fifoCounters, 0, numSets * sizeof(int));

    cache = (CacheBlock**)malloc(numSets * sizeof(CacheBlock*));
    if (!cache)
    {
        fprintf(stderr, "Failed to allocate memory for cache\n");
        exit(EXIT_FAILURE);
    }

    for (int i = 0; i<numSets; i++) 
    {
        cache[i] = (CacheBlock*)malloc(associativity * sizeof(CacheBlock));
        if (!cache[i]) {
            fprintf(stderr, "Failed to allocate memory for cache set %d\n", i);
            exit(EXIT_FAILURE);
        }
        for (int j = 0; j<associativity; j++)
        {
            cache[i][j].valid = false;
            cache[i][j].dirty = false;
            cache[i][j].tag = -1;
            cache[i][j].data = (byte*)malloc(blockSize);
            if (!cache[i][j].data) {
                fprintf(stderr, "Failed to allocate memory for cache block data\n");
                exit(EXIT_FAILURE);
            }
            memset(cache[i][j].data, 0, blockSize);
        }
    }
}

void decomposeAddress(int address, int* tag, int* index, int* offset)
{
    int offsetBits = log2(blockSize);
    int indexBits = log2(numSets);

    *tag = address >> (indexBits + offsetBits);
    *index = (address >> offsetBits) & ((1 << indexBits)-1);
    *offset = address & ((1 << offsetBits) - 1);

    printf("Decomposing Address: 0x%x -> tag=%d, index=%d, offset=%d (offsetBits=%d, indexBits=%d)\n",
           address, *tag, *index, *offset, offsetBits, indexBits);

    if (*index < 0 || *index >= numSets) {
        fprintf(stderr, "Invalid index calculated: %d\n", *index);
        exit(EXIT_FAILURE);
    }

    if (*offset < 0 || *offset >= blockSize) {
        fprintf(stderr, "Invalid offset calculated: %d\n", *offset);
        exit(EXIT_FAILURE);
    }
}

void processAccess(cacheAccess access)
{
    
    int tag, index, offset;
    decomposeAddress(access.address, &tag, &index, &offset);

   if (access.accessSize > blockSize || offset + access.accessSize > blockSize) {
        fprintf(stderr, "Access size exceeds block size\n");
        exit(EXIT_FAILURE);
    }


    bool hit = false;
    for (int i = 0; i<associativity; i++)
    {
        if (cache[index][i].valid && cache[index][i].tag == tag)
        {  
        hit = true;
        if (access.isStore)
        {
            cache[index][i].dirty = true;
            memcpy(&cache[index][i].data[offset], access.data, access.accessSize);
            printf("store 0x%x hit\n", access.address);
        }
        else
        {
            printf("load 0x%x hit %02hhx\n", access.address, cache[index][i].data[offset]);
        }
        return;
    }
}
    if (!hit)
    {
        handleMiss(access, tag, index, offset);
    }
}

void handleMiss(cacheAccess access, int tag, int index, int offset)
{
     // Validate the index to avoid out-of-bounds access
    if (index < 0 || index >= numSets) {
        fprintf(stderr, "Invalid index: %d\n", index);
        exit(EXIT_FAILURE);
    }

    if (offset + access.accessSize > blockSize) {
        fprintf(stderr, "Access size exceeds block size\n");
        exit(EXIT_FAILURE);
    }

    int replaceIndex = fifoCounters[index];

    fifoCounters[index]++;
    if (fifoCounters[index] >= associativity) {
    fifoCounters[index] = 0; // Wrap around when it exceeds associativity
    }

    //fancy evicting address from lower cache stuff
    if (cache[index][replaceIndex].valid)
    {
        int evictedAddy = (cache[index][replaceIndex].tag << (log2(numSets) + log2(blockSize))) | (index << log2(blockSize));
        printf("Evicting block at address 0x%x, dirty=%d\n", evictedAddy, cache[index][replaceIndex].dirty);
        if (cache[index][replaceIndex].dirty)
        {
            printf("replacement 0x%x dirty \n", evictedAddy);
            memcpy(&memory[evictedAddy], cache[index][replaceIndex].data, blockSize);
        }
        else
        {
            printf("replacement 0x%x clean\n", evictedAddy);
        }
    }

    //loading block into cache
    cache[index][replaceIndex].tag = tag;
    cache[index][replaceIndex].valid = true;
    cache[index][replaceIndex].dirty = access.isStore;
    printf("Loading block at aligned address 0x%x\n", access.address & ~(blockSize - 1));
    memcpy(cache[index][replaceIndex].data, &memory[access.address & ~(blockSize -1)], blockSize);

    if (access.isStore)
    {
        printf("store 0x%x miss\n", access.address);
        memcpy(&cache[index][replaceIndex].data[offset], access.data, access.accessSize);
    }
    else
    {
        printf("load 0x%x miss %02hhx\n", access.address, memory[access.address]);
    }
}

int log2(int n)
{
    int r =0;
    while (n>>=1) r++;
    return r;
}

void cleanup() {
    for (int i = 0; i < numSets; i++) {
        for (int j = 0; j < associativity; j++) {
            free(cache[i][j].data);
        }
        free(cache[i]);
    }
    free(cache);
    free(fifoCounters);
}
