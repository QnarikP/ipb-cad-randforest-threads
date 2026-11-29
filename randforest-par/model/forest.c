#include "forest.h"
#include <pthread.h>

#define NUM_THREADS 2

const DecisionTreeNode *train_model_tree(double **data,
                                         const RandomForestParameters *params,
                                         const struct dim *csv_dim,
                                         long *nodeId /* Ascending node ID generator */,
                                         const ModelContext *ctx,
                                         unsigned int *seed)
{
    DecisionTreeNode *root = empty_node(nodeId);
    DecisionTreeDataSplit data_split = calculate_best_data_split(data,
                                                                 params->max_features,
                                                                 csv_dim->rows,
                                                                 csv_dim->cols,
                                                                 ctx,
                                                                 seed);

    log_if_level(1, "calculated best split for the dataset in train_model_tree\n"
           "half1: %ld\nhalf2: %ld\nbest gini: %f\nbest value: %f\nbest index: %d\n",
           data_split.data[0].length,
           data_split.data[1].length,
           data_split.gini,
           data_split.value,
           data_split.index);

    populate_split_data(root, &data_split);

    // Start building the tree recursively.
    grow(root,
         params->max_depth,
         params->min_samples_leaf,
         params->max_features,
         1 /* Current depth. */,
         csv_dim->rows,
         csv_dim->cols,
         nodeId,
         ctx,
         seed);

    // Free any temp memory.
    free(data_split.data);

    return root;
}

typedef struct {
    double **data;
    const RandomForestParameters *params;
    const struct dim *csv_dim;
    const ModelContext *ctx;
    const DecisionTreeNode **random_forest;
    int tid;
    int nthreads;
    long nodeId;
    unsigned int seed;
} worker_args_t;

// each thread builds trees tid, tid+nthreads, tid+2*nthreads, ...
void *train_trees_thread(void *arg)
{
    worker_args_t *a = arg;

    for (size_t i = a->tid; i < a->params->n_estimators; i += a->nthreads)
    {
        a->random_forest[i] = train_model_tree(a->data, a->params, a->csv_dim,
                                               &a->nodeId, a->ctx, &a->seed);
    }

    return NULL;
}

const DecisionTreeNode **train_model(double **data,
                                     const RandomForestParameters *params,
                                     const struct dim *csv_dim,
                                     const ModelContext *ctx)
{
    // Random forest model which is stored as a contigious list of pointers to DecisionTreeNode structs.
    const DecisionTreeNode **random_forest = (const DecisionTreeNode **)
        malloc(sizeof(DecisionTreeNode *) * params->n_estimators);

    pthread_t th[NUM_THREADS];
    worker_args_t args[NUM_THREADS];

    // main thread is seeded with --seed, so this is reproducible and different for each fold
    unsigned int base_seed = rand();

    for (int t = 0; t < NUM_THREADS; t++)
    {
        args[t].data = data;
        args[t].params = params;
        args[t].csv_dim = csv_dim;
        args[t].ctx = ctx;
        args[t].random_forest = random_forest;
        args[t].tid = t;
        args[t].nthreads = NUM_THREADS;
        args[t].nodeId = 0; // own counter per thread, no race
        args[t].seed = base_seed + t;
        pthread_create(&th[t], NULL, train_trees_thread, &args[t]);
    }

    for (int t = 0; t < NUM_THREADS; t++)
    {
        pthread_join(th[t], NULL);
    }

    return random_forest;
}

int predict_model(const DecisionTreeNode ***random_forest, size_t n_estimators, double *row)
{
    int zeroes = 0;
    int ones = 0;
    for (size_t i = 0; i < n_estimators; ++i)
    {
        int prediction;
        make_prediction((*random_forest)[i] /* root of the tree */,
                        row,
                        &prediction);

        if (prediction == 0)
            zeroes++;
        else if (prediction == 1)
            ones++;
        else
        {
            printf("Error: currently only support binary classification, i.e. prediction values 0/1, got: %d\n",
                   prediction);
            exit(1);
        }
    }
    if (ones > zeroes)
        return 1;
    else
        return 0;
}

void free_random_forest(const DecisionTreeNode ***random_forest, const size_t length)
{
    long freeCount = 0;
    for (size_t idx = 0; idx < length; ++idx)
    {
        // Recursively free this DecisionTree rooted at the current node.
        free_decision_tree_node((*random_forest)[idx], &freeCount);
    }
    // Free the actual array of pointers to the nodes.
    free(*random_forest);

    log_if_level(2, "total DecisionTreeNode freed: %ld\n", freeCount);
}

void print_params(const RandomForestParameters *params)
{
    printf("using RandomForestParameters:\n  n_estimators: %ld\n  max_depth: %ld\n  min_samples_leaf: %ld\n  max_features: %ld\n",
           params->n_estimators,
           params->max_depth,
           params->min_samples_leaf,
           params->max_features);
}
