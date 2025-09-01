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
#define NUM_SEMAPHORES 207  // 1 mutex + 1 cook + 5 waiters + 200 customers
#define MUTEX 0        // Mutex for shared memory
#define COOK 1         // Cook semaphore
#define WAITER_BASE 2  // Waiter semaphores (5 total)
#define CUSTOMER_BASE 7 // Customer semaphores (200 total)
#define MINUTE 100000  // Time scaling: 1 minute = 100ms

int semid, shmid;
int *shm_ptr;  


void wait_sem(int sem_num) {
    while (semctl(semid, sem_num, GETVAL) == 0) {
        usleep(1000); 
    }
    semctl(semid, sem_num, SETVAL, 0); 
}

void signal_sem(int sem_num) {
    semctl(semid, sem_num, SETVAL, 1); 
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



void initialize_shared_memory() {
    key_t shm_key = ftok("cook.c", 'S');
    shmid = shmget(shm_key, SHM_SIZE, IPC_CREAT | 0666);
    if (shmid == -1) {
        perror("shmget failed");
        exit(1);
    }
    
    shm_ptr = (int*) shmat(shmid, NULL, 0);
    if (shm_ptr == (int*) -1) {
        perror("shmat failed");
        exit(1);
    }


    shm_ptr[0] = 0;  
    shm_ptr[1] = 10;
    shm_ptr[2] = 0;  
    shm_ptr[3] = 0;  

    shm_ptr[1100] = 1102; 
    shm_ptr[1101] = 1102; 

    
    for (int i = 0; i < 5; i++) {
        shm_ptr[100 + (i * 200)] = -1;  
        shm_ptr[101 + (i * 200)] = 0;   
        shm_ptr[102 + (i * 200)] = 104 + (i * 200);  
        shm_ptr[103 + (i * 200)] = 104 + (i * 200);  
    }

    printf("Shared memory and queues initialized!\n");
}


void initialize_semaphores() {
    key_t sem_key = ftok("cook.c", 'M');
    semid = semget(sem_key, NUM_SEMAPHORES, IPC_CREAT | 0666);
    if (semid == -1) {
        perror("semget failed");
        exit(1);
    }

    semctl(semid, MUTEX, SETVAL, 1);   
    semctl(semid, COOK, SETVAL, 0);    

    for (int i = 0; i < 5; i++) {
        semctl(semid, WAITER_BASE + i, SETVAL, 0);
    }

    for (int i = 0; i < 200; i++) {
        semctl(semid, CUSTOMER_BASE + i, SETVAL, 0);
    }

    printf("Semaphores initialized successfully!\n");
}

int dequeue_cooking_queue(int *waiter_id, int *customer_id, int *customer_cnt) {
    wait_sem(MUTEX); 

    int front = shm_ptr[1100];  
    int back = shm_ptr[1101];   

    if (front == back) {  
        signal_sem(MUTEX);
        return 0;
    }
    int index = 1102 + ((front - 1102) % 200) * 3;
    *waiter_id = shm_ptr[index];
    *customer_id = shm_ptr[index + 1];
    *customer_cnt = shm_ptr[index + 2];
    shm_ptr[1100]++; 

    signal_sem(MUTEX); 
    return 1;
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


void cmain(char cook_id) {  
     char t[10]; 
    while (1) {
        wait_sem(MUTEX);
        if (shm_ptr[0] >= 240) { 
            signal_sem(MUTEX);
            minutes_to_time_str(shm_ptr[0],t);
            printf("[%s] : Cook %c  : Leaving as restaurant is closed.\n",t , cook_id);
            exit(0); 
        }
        signal_sem(MUTEX);
        wait_sem(COOK);  
         while(1){
            wait_sem(MUTEX);
        if (shm_ptr[0] >= 240) { 
            signal_sem(MUTEX);
            minutes_to_time_str(shm_ptr[0],t);
            printf("[%s] : Cook %c  : Leaving as restaurant is closed.\n", t, cook_id);
            exit(0); 
        }
        signal_sem(MUTEX);
        int waiter_id, customer_id, customer_cnt;
        if (!dequeue_cooking_queue(&waiter_id, &customer_id, &customer_cnt)) {
            continue; 
        }
        int cooking_time = 5 * customer_cnt;
       
        minutes_to_time_str(shm_ptr[0],t);
        printf("[%s]     Cook %c : Preparing order (Waiter %c,Customer %d,Count %d)\n",
               t,cook_id,'U'+waiter_id, customer_id, customer_cnt);
        delay_and_update_time(cooking_time);
        wait_sem(MUTEX);
        shm_ptr[100 + (waiter_id * 200)] = customer_id; 
        signal_sem(WAITER_BASE + waiter_id); 
        minutes_to_time_str(shm_ptr[0],t);
        printf("[%s]                    Cook %c : Prepared order (Waiter %c,Customer %d,Count %d)\n",
               t,cook_id,'U' + waiter_id, customer_id, customer_cnt);
        signal_sem(MUTEX);
        
    }
    }
}


int main() {
    initialize_shared_memory();
    initialize_semaphores();

    pid_t cookC = fork();
    if (cookC == 0) {
        cmain('C');
        exit(0);
    }

    pid_t cookD = fork();
    if (cookD == 0) {
        cmain('D');
        exit(0);
    }

    
    wait(NULL);
    wait(NULL);

    
    shmdt(shm_ptr);
    shmctl(shmid, IPC_RMID, NULL);
    semctl(semid, 0, IPC_RMID);
    printf("Shared memory and semaphores removed!\n");

    return 0;
}
