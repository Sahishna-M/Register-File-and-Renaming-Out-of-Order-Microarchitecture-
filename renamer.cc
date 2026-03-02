#include "renamer.h"
#include <cassert>
#include <vector>

// Initializing the members of the class's constructor renamer
renamer::renamer(uint64_t n_log_regs, uint64_t n_phys_regs, uint64_t n_branches, uint64_t n_active)
{
    // making sure that the number of physical regsiters are greater than the number of logical registers
    assert(n_phys_regs > n_log_regs);

    //making sure that the maximum number of unresolved branches are in the range
    assert(1 <= n_branches && n_branches <= 64);

    // making sure that the active list size is greater than 0
    assert(n_active > 0);

    // assigning the values to the private variables
    log_regs = n_log_regs;
    phys_regs = n_phys_regs;
    branches = n_branches;
    active = n_active;

    // Allocating space for primary data structures
    RMT = new rmt[log_regs];                                    // RMT is the pointer that points to the first element of an array of rmt objects
    AMT = new amt[log_regs];                                    // AMT is the committed version, RMT is the speculative version
    AL = new al[active];                                        // Size of Active list is the maximum number of active instructions
    PRF = new uint64_t[phys_regs];                              // Physical register file is the number of physical registers available for allocation
    PRF_ready = new bool[phys_regs];                            // Same as the size of the PRF
    CHECKPOINT = new branch_checkpoint[branches];               // number of branches

    //Initializing all the structures

    //RMT and AMT initializiations to same values
    for(uint64_t i = 0; i < log_regs; i++)
    {
        RMT[i].rmt_phys_regs = i;
        AMT[i].amt_phys_regs = i;
    }

    //Free List initialization
    fl_size  = phys_regs - log_regs;
    FL.fl_free_regs = new uint64_t[fl_size];
    FL.fl_head = 0;                                    
    FL.fl_tail = 0;                                 
    FL.fl_head_phase = false;                                   // Phase of head and tail are different and pointers are same for FL which implies that FL is full
    FL.fl_tail_phase = true;

    // The FL contains the physical registers that are not consumed by the RMT/AMT
    uint64_t fl_index = 0;
    for(uint64_t i = log_regs; i < phys_regs; i++)
    {
        FL.fl_free_regs[fl_index] = i;
        fl_index++;
    }

    //Active list initialization
    al_head = 0;
    al_tail = 0;
    al_head_phase = false;                          // Active list is empty
    al_tail_phase = false;

    for(uint64_t i = 0; i < active; i++)
    {
        AL[i].al_dest_exist = false;
        AL[i].al_completed = false;
        AL[i].al_exception = false;
        AL[i].al_load_violation = false;
        AL[i].al_branch_mispred = false;
        AL[i].al_value_mispred = false;
        AL[i].al_load = false;
        AL[i].al_store = false;
        AL[i].al_branch = false;
        AL[i].al_amo = false;
        AL[i].al_csr = false;
    }

    //PRF initialization
    for(uint64_t i = 0; i < phys_regs; i++)
    {
        PRF[i] = 0;
       PRF_ready[i] = true;
    }

    //GBM initialization
    GBM = 0;

    //Branch checkpoint intialization
    for(uint64_t i = 0; i < branches; i++)
    {
        CHECKPOINT[i].rmt_checkpointed = new rmt[log_regs];              // Initializing RMT to checkpoint
        for(uint64_t j = 0; j < log_regs; j++)
        {
            CHECKPOINT[i].rmt_checkpointed[j].rmt_phys_regs = 0;               // RMT and AMT are the same, pipeline is empty
        }
        CHECKPOINT[i].fl_head = FL.fl_head;                              // Assigning the free list head and head_phase
        CHECKPOINT[i].fl_head_phase = FL.fl_head_phase;
        CHECKPOINT[i].gbm = 0;
    }
}

// The Rename Stage must stall if there aren't enough free physical
// registers available for renaming all logical destination registers
// in the current rename bundle.

bool renamer :: stall_reg(uint64_t bundle_dst)
{
    uint64_t free_regs;

    if(FL.fl_head == FL.fl_tail && FL.fl_head_phase == FL.fl_tail_phase)  free_regs = 0;      // There are no free regs (FL is empty)

    else if(FL.fl_head == FL.fl_tail)  free_regs = fl_size;                                         // FL is full, all registers are available
    
    else if(FL.fl_head_phase == FL.fl_tail_phase) free_regs = FL.fl_tail - FL.fl_head;                   // Tail is ahead of the head and wrap around condition has not been achieved

    else free_regs = fl_size - (FL.fl_head - FL.fl_tail);       // Head is ahead of the tail, wrap around condition is achieved

    if(free_regs < bundle_dst) return true;
    else return false;
}

// The Rename Stage must stall if there aren't enough free
// checkpoints for all branches in the current rename bundle.

bool renamer :: stall_branch(uint64_t bundle_branch)
{
    int free_checkpoints = 0;                       

    for(int i = 0; i < branches; i++)
    {
        if(((GBM >> i) & 1) == 0)
        {
            free_checkpoints++;                 // Counting the numbe of 0s in the GBM which implies the number of free checkpoints
        }
    }

    if(free_checkpoints < bundle_branch)    return true;

    else return false;
}

// This function is used to get the branch mask for an instruction.

uint64_t renamer :: get_branch_mask()
{
    return GBM;                 // The branch mask of the onstruction is same as GBM
}

// This function is used to rename a single source register.

uint64_t renamer :: rename_rsrc(uint64_t log_reg)
{
    return RMT[log_reg].rmt_phys_regs;          // returning the physical register value of that logical register
}

// This function is used to rename a single destination register.

uint64_t renamer :: rename_rdst(uint64_t log_reg)
{
    uint64_t physical_reg = FL.fl_free_regs[FL.fl_head];        

    PRF_ready[physical_reg] = false;                        // The physical register is being used to rename logical register in RMT
    
    RMT[log_reg].rmt_phys_regs = physical_reg;              // Renaming the logical register in the RMT

    FL.fl_head++;                                           // To make sure that this physical register is no longer available in the free list

    // Wrap around condition
    if(FL.fl_head == fl_size)
    {
        FL.fl_head = 0;
        FL.fl_head_phase = !FL.fl_head_phase;
    }  

    return physical_reg;
}


// This function creates a new branch checkpoint.

uint64_t renamer :: checkpoint()
{
    int branch_ID = -1;

    // finding a branch ID for the instruction
    for(uint64_t i = 0; i < branches; i++)
    {
        if(((GBM >> i) & 1) == 0)
        {
            branch_ID = i;
            break;
        }
    } 

    //Assert that free bit exists
    assert(branch_ID != -1);

    // Copying current RMT into checkpointed position
    for(uint64_t i = 0; i < log_regs; i++)
    {
        CHECKPOINT[branch_ID].rmt_checkpointed[i].rmt_phys_regs = RMT[i].rmt_phys_regs;
    }

    // Copying FL parameters into checkpointed GBM
    CHECKPOINT[branch_ID].fl_head = FL.fl_head;
    CHECKPOINT[branch_ID].fl_head_phase = FL.fl_head_phase;

    //Marking the GBM branch_ID bit to 1 so that it is not assigned to any other instruction
    CHECKPOINT[branch_ID].gbm = GBM;
    GBM = GBM | (1ULL << branch_ID);
    
    return branch_ID;
    return 0;
}

// The Dispatch Stage must stall if there are not enough free 
// entries in the Active List for all instructions in the current
// dispatch bundle.

bool renamer :: stall_dispatch(uint64_t bundle_inst)
{
    uint64_t free_regs = 0;
    uint64_t used_regs = 0;

    if(al_head == al_tail && al_head_phase == al_tail_phase)   free_regs = active;   // AL is empty

    else if (al_head == al_tail)    free_regs = 0;     // AL is full

    else if(al_head_phase == al_tail_phase)  free_regs = active - (al_tail - al_head);  // Tail is ahead of the head, wrap around condition is not achieved

    else free_regs = al_head - al_tail;             // Head is ahead of the tail, wrap around condition is achieved
 
    if(free_regs < bundle_inst) return true;
    else return false;
}
    
// This function dispatches a single instruction into the Active List.

uint64_t renamer :: dispatch_inst(bool dest_valid, uint64_t log_reg, uint64_t phys_reg, bool load, bool store, bool branch, bool amo, bool csr, uint64_t PC)
{
    uint64_t tail = al_tail;
    AL[tail].al_dest_exist = dest_valid;
    
    if(dest_valid)
    {
        AL[tail].al_log_reg_dest = log_reg;
        AL[tail].al_phys_reg_dest = phys_reg;
    }

    // Setting all the below bits to false as the instruction is just being dispatched
    AL[tail].al_completed = false;
    AL[tail].al_exception = false;
    AL[tail].al_load_violation = false;
    AL[tail].al_branch_mispred = false;
    AL[tail].al_value_mispred = false;

    // Storing the given values into the instruction in the AL
    AL[tail].al_load = load;
    AL[tail].al_store = store;
    AL[tail].al_branch = branch;
    AL[tail].al_amo = amo;
    AL[tail].al_csr = csr;
    AL[tail].al_pc = PC;
    AL[tail].al_phase = al_tail_phase;

    al_tail++;

    // Wrap around condition
    if(al_tail == active)
    {
        al_tail = 0;
        al_tail_phase = !al_tail_phase;
    }

    return tail;
}

// Test the ready bit of the indicated physical register.

bool renamer :: is_ready(uint64_t phys_reg)
{
    return PRF_ready[phys_reg];
}

// Clear the ready bit of the indicated physical register.

void renamer :: clear_ready(uint64_t phys_reg)
{
    PRF_ready[phys_reg] = false;
}

//////////////////////////////////////////
// Functions related to the Reg. Read   //
// and Execute Stages.                  //
//////////////////////////////////////////

// Return the contents (value) of the indicated physical register.

uint64_t renamer :: read(uint64_t phys_reg)
{
    return PRF[phys_reg];
}

// Set the ready bit of the indicated physical register.

void renamer :: set_ready(uint64_t phys_reg)
{
    PRF_ready[phys_reg] = true;
}

//////////////////////////////////////////
// Functions related to Writeback Stage.//
//////////////////////////////////////////

// Write a value into the indicated physical register.

void renamer :: write(uint64_t phys_reg, uint64_t value)
{
    PRF[phys_reg] = value;
}

// Set the completed bit of the indicated entry in the Active List.

void renamer :: set_complete(uint64_t AL_index)
{
    AL[AL_index].al_completed = true;
}

// This function is for handling branch resolution.
void renamer :: resolve(uint64_t AL_index, uint64_t branch_ID, bool correct)
{
    // branch was predicted correctly
    if(correct)
    {
        // clearing the branch's bit in the GBM
        GBM = GBM & ~(1ULL << branch_ID);
        
        // clearing the bit in branch's all checkpointed GBM's
        for(uint64_t i = 0; i < branches; i++)
        {
            CHECKPOINT[i].gbm = CHECKPOINT[i].gbm & ~(1ULL << branch_ID);    
        }
    }

    //branch was mispredicted
    else
    {
        // Restoring the GBM from the branch's checkpoint
        GBM = CHECKPOINT[branch_ID].gbm;
        // Mispredicted branch's bit is cleared in the restored GBM
        GBM = GBM & ~(1ULL << branch_ID);

        // Restoring the RMT using the branch's checkpoint
        for(uint64_t i = 0; i < log_regs; i++)
        {
            RMT[i].rmt_phys_regs = CHECKPOINT[branch_ID].rmt_checkpointed[i].rmt_phys_regs;
        }

        // Restoring the Free List head pointer and its phase bit using the branch's checkpoint
        
        FL.fl_head = CHECKPOINT[branch_ID].fl_head;
        FL.fl_head_phase = CHECKPOINT[branch_ID].fl_head_phase;

        // AL_tail should point to the empty slot after the branch
        al_tail = AL_index + 1;
        al_tail_phase = AL[AL_index].al_phase;

        //Restoring the Active list tail pointer and its phase bit corresponding to the entry after the branch's entry
        if(al_tail == active)
        {
            al_tail = 0;
            al_tail_phase = !al_head_phase;
        }
    }
}

//////////////////////////////////////////
// Functions related to Retire Stage.   //
//////////////////////////////////////////

// This function allows the caller to examine the instruction at the head of the Active List.

bool renamer :: precommit(bool &completed, bool &exception, bool &load_viol, bool &br_misp, bool &val_misp,
	                      bool &load, bool &store, bool &branch, bool &amo, bool &csr, uint64_t &PC)
{
    if(al_head == al_tail && al_head_phase == al_tail_phase)
    {
       return false;
    }

    // Storing the below values of the particular instruction in AL into the corresponding variables
    completed  = AL[al_head].al_completed;
    exception = AL[al_head].al_exception;
    load_viol = AL[al_head].al_load_violation;
    br_misp = AL[al_head].al_branch_mispred;
    val_misp = AL[al_head].al_value_mispred;
    load = AL[al_head].al_load;
    store = AL[al_head].al_store;
    branch = AL[al_head].al_branch;
    amo = AL[al_head].al_amo;
    csr = AL[al_head].al_csr;
    PC = AL[al_head].al_pc;

    return true;
}

// This function commits the instruction at the head of the Active List.

void renamer :: commit()
{
    assert(!(al_head == al_tail && al_head_phase == al_tail_phase));
    assert(AL[al_head].al_completed == true);
    assert(AL[al_head].al_exception == false);
    assert(AL[al_head].al_load_violation == false);

    if (AL[al_head] .al_dest_exist)
    {
        uint64_t log_reg = AL[al_head].al_log_reg_dest;

        // Sending the physical register back to the free list
        FL.fl_free_regs[FL.fl_tail] = AMT[log_reg].amt_phys_regs;

        FL.fl_tail++;

        if(FL.fl_tail == fl_size)
        {
            FL.fl_tail = 0;
            FL.fl_tail_phase = !FL.fl_tail_phase;
        }

        // Committing the new physical register into the AMT
        AMT[log_reg].amt_phys_regs = AL[al_head].al_phys_reg_dest;
    }

    if(al_head == active - 1) 
    {
        al_head = 0;
        al_head_phase = !al_head_phase;
    }
    else al_head++;   
}

// Squash the renamer class.
//
// Squash all instructions in the Active List and think about which
// sructures in your renamer class need to be restored, and how.
//
// After this function is called, the renamer should be rolled-back
// to the committed state of the machine and all renamer state
// should be consistent with an empty pipeline.

void renamer :: squash()
{
    // Clearing the active list
    al_head = 0;
    al_tail = 0;
    al_head_phase = false;
    al_tail_phase = false;

    // Clearing the branches
    GBM = 0;

    // Restoring the RMT
    std::vector<bool> phys_in_amt(phys_regs, false);

    for(uint64_t i = 0; i < log_regs ; i++)
    {
        // Copying the element from AMT to RMT
        RMT[i].rmt_phys_regs = AMT[i].amt_phys_regs;

        // Tagging the physical register as used by setting it to true
        phys_in_amt[AMT[i].amt_phys_regs] = true;

       // These physical registers are used so set their ready bit

       PRF_ready[AMT[i].amt_phys_regs] = true;
    }

    // Restore the coreect free list
    FL.fl_head = 0;
    FL.fl_tail = 0;
    FL.fl_head_phase = false;
    FL.fl_tail_phase = false;

    for(uint64_t i = 0; i < phys_regs; i++)
    {
        if(phys_in_amt[i] == false)
        {
            // Adding the physical register at the tail
            FL.fl_free_regs[FL.fl_tail] = i;
            // Increment tail after adding
            FL.fl_tail++;

            // Wrap around condition
            if(FL.fl_tail == fl_size)
            {
                FL.fl_tail = 0;
                FL.fl_tail_phase = !FL.fl_tail_phase;
            }
        }
   }
}

/////////////////////////////////////////////////////////////////////
// Functions for individually setting the exception bit,
// load violation bit, branch misprediction bit, and
// value misprediction bit, of the indicated entry in the Active List.
/////////////////////////////////////////////////////////////////////

void renamer :: set_exception(uint64_t AL_index)
{
    AL[AL_index].al_exception = true;
}

void renamer :: set_load_violation(uint64_t AL_index)
{
    AL[AL_index].al_load_violation = true;
}

void renamer :: set_branch_misprediction(uint64_t AL_index)
{
    AL[AL_index].al_branch_mispred = true;
}

void renamer :: set_value_misprediction(uint64_t AL_index)
{
    AL[AL_index].al_value_mispred = true;
}

// Query the exception bit of the indicated entry in the Active List.

bool renamer :: get_exception(uint64_t AL_index)
{
    return AL[AL_index].al_exception;
}