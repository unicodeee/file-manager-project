#include "filesystem.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <limits.h>

bool buildList(void)
{
    cleanupStorage();

    for (int number = NUM_SECTORS - 1; number >= 1; --number) { // sectors 1 - 99
        nodeType *node = malloc(sizeof(*node));
        if (node == NULL) {
            cleanupStorage();
            return false;
        }

        node->info = number;
        node->link = FREE_SECTOR_LIST;
        FREE_SECTOR_LIST = node;
    }

    return true;
}

int Remove(void)
{
    if (FREE_SECTOR_LIST == NULL) {
        return -1;
    }

    nodeType *removed = FREE_SECTOR_LIST;
    const int sector_number = removed->info;
    FREE_SECTOR_LIST = removed->link;
    free(removed);
    return sector_number;
}

bool Insert(int sector_number)
{
    if (sector_number <= 0 || sector_number >= NUM_SECTORS) {
        return false;
    }

    for (nodeType *node = FREE_SECTOR_LIST; node != NULL; node = node->link) {
        if (node->info == sector_number) {
            return false;
        }
    }

    nodeType *node = malloc(sizeof(*node));
    if (node == NULL) {
        return false;
    }

    node->info = sector_number;
    node->link = FREE_SECTOR_LIST;
    FREE_SECTOR_LIST = node;
    return true;
}

int allocateSector(void){
	int sector_number = Remove();

	if(sector_number == -1){
		return -1;
	}

	memset(&sector[sector_number],0,sizeof(sector[sector_number]));

	sector[sector_number].data.backf = -1;
	sector[sector_number].data.frwdf = -1;

	return sector_number;
}

bool releaseSector(int sector_number){
	if(sector_number <= 0 || sector_number >= NUM_SECTORS){
		return false;
	} 

	if(!Insert(sector_number)){
		return false;
	}

	memset(&sector[sector_number],0,sizeof(sector[sector_number]));

	sector[sector_number].data.backf = -1;
	sector[sector_number].data.frwdf = -1;

	return true;
}

bool releaseFileChain(int first_sector){
	int chain[NUM_SECTORS];
	bool visited[NUM_SECTORS] = {false};
	int count = 0;
	int current = first_sector;

	while(current != -1){
		if(current <= 0 || current >= NUM_SECTORS || visited[current] || count >= NUM_SECTORS){
			return false;
		}
		visited[current] = true;
		chain[count++] = current;

		current = sector[current].data.frwdf;
	}
	for(int i=0; i < count; i++){
		if(!releaseSector(chain[i])){
			return false;
		}
	}
	return true;
}

bool releaseDirectoryChain(int first_sector){
	int chain[NUM_SECTORS];
	bool visited[NUM_SECTORS] = {false};
	int count = 0;
	int current = first_sector;

	while(current != 0 && current != -1){
		if(current < 0 || current >= NUM_SECTORS || visited[current] || count >= NUM_SECTORS){
			return false;	
		}
		visited[current] = true;
		
		for(int i = 0; i < NUM_DIRECTORY_ENTRIES; i++){
			if(sector[current].directory.dir[i].type != TYPE_FREE){
				return false;
			}
		}

		chain[count++] = current;
		current = sector[current].directory.frwd;
	}

	for(int i = 0; i < count; i++){
		if(!releaseSector(chain[i])){
			return false;
		}
	}
	return true;
}

void cleanupStorage(void)
{
    while (FREE_SECTOR_LIST != NULL) {
        nodeType *removed = FREE_SECTOR_LIST;
        FREE_SECTOR_LIST = removed->link;
        free(removed);
    }
}

bool openFile(char mode, const char *name)
{
    if(open_file.is_open){
	puts("Error: A file is already open.");
	return false;
    }

    mode = (char)toupper((unsigned char)mode);

    if(mode != 'I' && mode != 'O' && mode != 'U'){
	puts("Error: Mode must be I,O, or U.");
	return false;
    }

    int directory_sector = -1;
    int entry_index = -1;

    if(name == NULL || name[0] == '\0' || !findEntry(CURRENT_DIRECTORY, name, &directory_sector, &entry_index)){
    	puts("Error: File not found.");
    	return false;
    }

    DirectoryEntry *entry = &sector[directory_sector].directory.dir[entry_index];

    if(entry->type != TYPE_USER_FILE){
	puts("Error: Cannot open a directory as a file.");
        return false;
    }

    open_file.is_open = true;
    open_file.directory_sector = directory_sector;
    open_file.entry_index = entry_index;
    open_file.mode = mode;

    if(mode == 'O'){
	open_file.position = entry->size;
    }else{
	open_file.position = 0;
    }

    printf("Opened '%s' in %c mode.\n",name,mode);
    return true;
}

void closeFile(void)
{
    if(!open_file.is_open){
	puts("Error: No file is currently open.");
	return;
    }
    open_file = (OpenFileState){false, -1, -1, '\0', 0};
    
    puts("File closed.");
}

bool readFile(size_t byte_count)
{
    if(!open_file.is_open || (open_file.mode != 'I' && open_file.mode != 'U')){
	printf("Error: File must be open in I or U mode.\n");
	return false;
    }
   
    if(open_file.directory_sector < 0 ||
       open_file.directory_sector >= NUM_SECTORS ||
       open_file.entry_index < 0 ||
       open_file.entry_index >= NUM_DIRECTORY_ENTRIES){
   	puts("Error: Invalid open-file location.");
	return false;    	
    }
    
    DirectoryEntry *entry = &sector[open_file.directory_sector].directory.dir[open_file.entry_index];
 
    if(entry->type != TYPE_USER_FILE ||
       entry->size < 0 ||
       open_file.position < 0 ||
       open_file.position > entry->size){
	printf("Error: Invalid file information.\n");
	return false;
    }

    size_t remaining = (size_t)entry->size - (size_t)open_file.position;

    size_t bytes_to_read = byte_count < remaining ? byte_count : remaining;

    if(bytes_to_read == 0){
	return true;
    }

    int current = entry->link;

    if(current <= 0 || current >= NUM_SECTORS){
	printf("Error: Invalid data-sector link.\n");
        return false;
    }
  
   size_t sector_offset = (size_t)open_file.position / DATA_SIZE;

   size_t position_in_sector = (size_t)open_file.position % DATA_SIZE;

   bool visited[NUM_SECTORS] = {false};

   for(size_t i = 0; i < sector_offset; i++){
	if(current <= 0 || current >= NUM_SECTORS || visited[current]){
		puts("Error: Invalid or cyclic data chain.");
		return false;
	}
	
	visited[current] = true;
	current = sector[current].data.frwdf; 
   }

   char *buffer = malloc(bytes_to_read);

   if(buffer == NULL){
	printf("Error: Unable to allocate read buffer.\n");
	return false;
   }

   size_t copied = 0;
  
   while(copied < bytes_to_read){
	if(current <= 0 || current >= NUM_SECTORS || visited[current]){
		free(buffer);
		printf("Error: Invalid or cyclic data chain.\n");
		return false;
	}
	
	visited[current] = true;

	size_t available = DATA_SIZE - position_in_sector;
	size_t needed = bytes_to_read - copied;

	size_t amount = available < needed ? available : needed;

	memcpy(buffer+copied, sector[current].data.userdata+position_in_sector, amount);

	copied += amount;
        position_in_sector = 0;

	if(copied < bytes_to_read) {
		current = sector[current].data.frwdf;
	}
   }
   
   fwrite(buffer, 1, bytes_to_read, stdout);
   putchar('\n');

   free(buffer);

   open_file.position += (int)bytes_to_read;

   return true;
}

bool writeFile(size_t byte_count, const char *data)
{
    if(!open_file.is_open || (open_file.mode != 'O' && open_file.mode != 'U')){
	puts("Error: File must be open in O or U mode.");
        return false;
    }

    if(data == NULL || byte_count > strlen(data)){
	puts("Error: Not enough data provided.");
        return false;
    }

    DirectoryEntry *entry = &sector[open_file.directory_sector].directory.dir[open_file.entry_index];

    if(entry->type != TYPE_USER_FILE || open_file.position < 0 || open_file.position > entry->size ||
       byte_count > (size_t)SHRT_MAX - (size_t)open_file.position){
	puts("Error: Invalid file information or file size.");
	return false;
    }

    if(byte_count == 0){
	return true;
    }

    size_t end_position = (size_t)open_file.position + byte_count;

    size_t old_sector_count = entry->size == 0 ? 0 : ((size_t)entry->size + DATA_SIZE - 1) / DATA_SIZE;

    size_t required_sector_count = (end_position + DATA_SIZE - 1) / DATA_SIZE;

    int data_sectors[NUM_SECTORS];
    int sector_count = 0;
    int current_sector = entry->size == 0 ? 0 : entry->link;

    bool visited[NUM_SECTORS] = {false};

    while(current_sector != 0 && current_sector != -1){
	if(current_sector < 1 || current_sector >= NUM_SECTORS || visited[current_sector] || sector_count >=
           NUM_SECTORS){
		puts("Error: Invalid existing data chain.");
		return false;
	}
	visited[current_sector] = true;
	data_sectors[sector_count++] = current_sector;

	current_sector = sector[current_sector].data.frwdf;
    }

    if((size_t)sector_count != old_sector_count){
	puts("Error: Data chain does not match file size.");
	return false;
    }

    int new_sectors[NUM_SECTORS];
    int new_sector_count = 0;

    while((size_t)(sector_count + new_sector_count) < required_sector_count){
	int new_sector = allocateSector();

	if(new_sector == -1){
		for(int i=0; i < new_sector_count; i++){
			releaseSector(new_sectors[i]);
		}
		puts("Error: Not enough free sectors.");
 		return false;
	}
	new_sectors[new_sector_count++] = new_sector;
    }

    for(int i=0; i < new_sector_count; i++){
	data_sectors[sector_count + i] = new_sectors[i];
    }

    int total_sectors = sector_count + new_sector_count;

    for(int i=0; i < total_sectors; i++){
	sector[data_sectors[i]].data.backf = (i == 0) ? -1 : data_sectors[i-1];
	sector[data_sectors[i]].data.frwdf = (i == total_sectors - 1) ? -1 : data_sectors[i+1];
    }

    entry->link = data_sectors[0];

    size_t copied = 0;
    size_t current_position = (size_t)open_file.position;

    while(copied < byte_count){
	size_t sector_index = current_position / DATA_SIZE;
	size_t position_in_sector = current_position % DATA_SIZE;

	size_t available = DATA_SIZE - position_in_sector;
	size_t remaining = byte_count - copied;
 	size_t amount = available < remaining ? available : remaining;

	memcpy(sector[data_sectors[sector_index]].data.userdata+position_in_sector,data+copied,amount);
	copied += amount;
	current_position += amount;
    }
    
    if(end_position > (size_t)entry->size){
	entry->size = (short)end_position;
    }

    open_file.position += (int)byte_count;

    return true;
}

bool seekFile(size_t position)
{
    if(!open_file.is_open){
	puts("Error: No file is currently open.");
	return false;
    }

    if(open_file.directory_sector < 0 || open_file.directory_sector >= NUM_SECTORS || open_file.entry_index
       < 0 || open_file.entry_index >= NUM_DIRECTORY_ENTRIES){
	puts("Error: Invalid open-file location.");
	return false;
    }

    DirectoryEntry *entry = &sector[open_file.directory_sector].directory.dir[open_file.entry_index];

    if(entry->type != TYPE_USER_FILE){
	puts("Error: Open file is invalid.");
   	return false;
    }

    if(position > (size_t)entry->size){
	puts("Error: Position is outside the file boundaries.");
	return false;
    }

    open_file.position = position;

    return true;
}
