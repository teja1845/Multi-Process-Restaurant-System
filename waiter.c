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



void enqueue_cooking_request(int waiter_id, int customer_id, int customer_cnt) {

    int back = shm_ptr[1101];  
    int index = 1102 + ((back - 1102) % 200) * 3;

    shm_ptr[index] = waiter_id;
    shm_ptr[index + 1] = customer_id;
    shm_ptr[index + 2] = customer_cnt;
    shm_ptr[1101]++; 
    signal_sem(COOK); 
}

int dequeue_waiter_queue(int waiter_id, int *customer_id, int *customer_cnt) {
    int front = shm_ptr[102 + (waiter_id * 200)]; 
    int back = shm_ptr[103 + (waiter_id * 200)];  

    if (front == back) {  
        return 0;
    }

    int index = 104 + (waiter_id * 200) + ((front - 104 - (waiter_id * 200)) % 100) * 2;
    *customer_id = shm_ptr[index];
    *customer_cnt = shm_ptr[index + 1];

    
    shm_ptr[102 + (waiter_id * 200)] += 2;  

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


void wmain(int waiter_id) {
    printf("Waiter %c ready\n", 'U' + waiter_id);
    int fr_offset = 100 + (waiter_id * 200); 
    int po_offset = 101 + (waiter_id * 200); 

    char t[10];

    while (1) {
        wait_sem(MUTEX);
        if (shm_ptr[0] >= 240) { 
            signal_sem(MUTEX);
             minutes_to_time_str(shm_ptr[0],t);
            printf("[%s]    Waiter %c : Leaving as restaurant is closed.\n", t, 'U'+waiter_id);
            exit(0); 
        }
        signal_sem(MUTEX);
        wait_sem(WAITER_BASE + waiter_id); 

        wait_sem(MUTEX);

       
        if (shm_ptr[fr_offset] != -1) {
            int customer_id = shm_ptr[fr_offset];
            shm_ptr[fr_offset] = -1; 
            signal_sem(CUSTOMER_BASE + customer_id); 
             minutes_to_time_str(shm_ptr[0],t);
            printf("[%s]            Waiter %c : Served food to Customer %d\n",t, 'U'+waiter_id, customer_id);
            signal_sem(MUTEX); 
            
        }
       
        else if (shm_ptr[po_offset] > 0) {
            int customer_id, customer_cnt;

            
            if (dequeue_waiter_queue(waiter_id, &customer_id, &customer_cnt)) {
                shm_ptr[po_offset]--; 
               
                signal_sem(MUTEX);  

                

                delay_and_update_time(1); 
                 minutes_to_time_str(shm_ptr[0],t);
                printf("[%s]     Waiter %c : Taking Order from Customer %d(Count %d)\n",t, 'U'+waiter_id, customer_id,customer_cnt);
                fflush(stdout);

                
                wait_sem(MUTEX);
                enqueue_cooking_request(waiter_id, customer_id, customer_cnt);
                signal_sem(CUSTOMER_BASE + customer_id);
                signal_sem(MUTEX);

                
            } else {
                signal_sem(MUTEX); 
            }
        } else {
            signal_sem(MUTEX); 
        }
    }
}

int main() {
    attach_shared_memory();
    attach_semaphores();

    pid_t waiters[5];

    for (int i = 0; i < 5; i++) {
        waiters[i] = fork();
        if (waiters[i] == 0) {
            wmain(i); 
            exit(0);
        }
    }

    
    for (int i = 0; i < 5; i++) {
        wait(NULL);
    }

    
    shmdt(shm_ptr);
    printf("Waiter processes terminated.\n");

    return 0;
}
