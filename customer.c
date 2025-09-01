#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/ipc.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>

#define SHM_KEY 12345  
#define SEM_KEY 54321  
#define SHM_SIZE 2000 * sizeof(int) 
#define NUM_SEMAPHORES 207  
#define MUTEX 0        
#define COOK 1         
#define WAITER_BASE 2  
#define CUSTOMER_BASE 7 
#define MINUTE 100000  

int semid, shmid;
int *shm_ptr;  

typedef struct {
    int id;
    int arrival_time;
    int count;
} Customer;

Customer customers[200];
int customer_count = 0;


void wait_sem(int sem_num) {
    while (semctl(semid, sem_num, GETVAL) == 0) {
        usleep(1000); 
    }
    semctl(semid, sem_num, SETVAL, 0); 
}

void signal_sem(int sem_num) {
    semctl(semid, sem_num, SETVAL, 1); 
}

void attach_shared_memory() {
    key_t shm_key = ftok("cook.c", 'S');
    shmid = shmget(shm_key, SHM_SIZE, 0666);
    if (shmid == -1) {
        perror("shmget failed");
        exit(1);
    }
    
    shm_ptr = (int*) shmat(shmid, NULL, 0);
    if (shm_ptr == (int*) -1) {
        perror("shmat failed");
        exit(1);
    }
}

void attach_semaphores() {
    key_t sem_key = ftok("cook.c", 'M');
    semid = semget(sem_key, NUM_SEMAPHORES, 0666);
    if (semid == -1) {
        perror("semget failed");
        exit(1);
    }
}

void minutes_to_time_str(int total_minutes, char *time_str) {
    int hours = 11 + (total_minutes / 60);  
    int minutes = total_minutes % 60;
    char period[] = "AM";

   
    if (hours >= 12) {
        period[0] = 'P';
        if (hours > 12) hours -= 12;  
    }

   
    sprintf(time_str, "%02d:%02d %s", hours, minutes, period);
}


void enqueue_waiter_queue(int waiter_id, int customer_id, int customer_cnt) {
    wait_sem(MUTEX); 
    int back = shm_ptr[103 + (waiter_id * 200)];  
    int index = 104 + (waiter_id * 200) + ((back - (104 + (waiter_id * 200))) % 100) * 2;

    shm_ptr[index] = customer_id;
    shm_ptr[index + 1] = customer_cnt;

    shm_ptr[103 + (waiter_id * 200)] += 2; 
    shm_ptr[101 + (waiter_id * 200)]++;   

    signal_sem(MUTEX); 
    
}

void delay_and_update_time(int delay_minutes) {
     wait_sem(MUTEX);

    int curr_time = shm_ptr[0];  

     signal_sem(MUTEX);
    
    usleep(delay_minutes * MINUTE);  

     wait_sem(MUTEX);

    int new_time = curr_time + delay_minutes;  
    if (new_time < shm_ptr[0]) {
        
    } else {
        shm_ptr[0] = new_time;  
    }

     signal_sem(MUTEX);
}


void cmain(int customer_id, int arrival_time, int customer_cnt) {
    char t[10];
    int curr_time;
    delay_and_update_time(arrival_time ); 
    if (shm_ptr[0] >= 240) {
         minutes_to_time_str(shm_ptr[0],t);
        printf("[%s]    Customer %d arrived after 3:00 PM and left.\n", t,customer_id);
        exit(0);
    }

    wait_sem(MUTEX); 

    if (shm_ptr[1] <= 0) {
         minutes_to_time_str(shm_ptr[0],t);
        printf("[%s]     Customer %d leaves(no empty table found).\n",t, customer_id);
        signal_sem(MUTEX); 
        exit(0);
    }
        
   
    shm_ptr[1]--; 
     minutes_to_time_str(shm_ptr[0],t);
    printf("[%s]     Customer %d arrives(count = %d) \n",t, customer_id,customer_cnt);
    signal_sem(MUTEX); 

    

    
    wait_sem(MUTEX);
    int waiter_id = shm_ptr[2];
    shm_ptr[2] = (shm_ptr[2] + 1) % 5; 
    signal_sem(MUTEX);
    

    enqueue_waiter_queue(waiter_id, customer_id, customer_cnt);
    
    signal_sem(WAITER_BASE + waiter_id); 
    wait_sem(CUSTOMER_BASE + customer_id);
     minutes_to_time_str(shm_ptr[0],t);
    printf("[%s]    Customer %d : Placed order to Waiter %c \n",t, customer_id,'U'+waiter_id);


    wait_sem(CUSTOMER_BASE + customer_id);
     minutes_to_time_str(shm_ptr[0],t);
    printf("[%s]            Customer %d gets food [Waiting time %d]\n",t, customer_id,shm_ptr[0]-arrival_time);
   

    delay_and_update_time(30 );

    wait_sem(MUTEX);
    shm_ptr[1]++; 
     minutes_to_time_str(shm_ptr[0],t);
    printf("[%s]            Customer %d finishes eating and leaves \n",t, customer_id);
    signal_sem(MUTEX);

    
    exit(0);
}


void read_customers_from_file() {
    FILE *file = fopen("customers.txt", "r");
    if (!file) {
        perror("Failed to open customers.txt");
        exit(1);
    }

    while (fscanf(file, "%d %d %d", &customers[customer_count].id, 
                  &customers[customer_count].arrival_time, 
                  &customers[customer_count].count) == 3) {
        if (customers[customer_count].id == -1) break; 
        customer_count++;
    }

    fclose(file);
}

int compare_customers(const void *a, const void *b) {
    Customer *c1 = (Customer *)a;
    Customer *c2 = (Customer *)b;
    
    if (c1->arrival_time == c2->arrival_time) {
        return c1->id - c2->id; 
    }
    return c1->arrival_time - c2->arrival_time; 
}


int main() {
    attach_shared_memory();
    attach_semaphores();
    read_customers_from_file();  
    qsort(customers, customer_count, sizeof(Customer), compare_customers);

   
    for (int i = 0; i < customer_count; i++) {
        
        pid_t pid = fork();
        if (pid == 0) {
            cmain(customers[i].id, customers[i].arrival_time, customers[i].count);
            exit(0);
        }
    }

    while (wait(NULL) > 0);

    shmdt(shm_ptr);
    printf("All customers have been served.\n");

    return 0;
}