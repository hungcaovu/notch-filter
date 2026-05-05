/* ==================================== JUCER_BINARY_RESOURCE ====================================

   This is an auto-generated file: Any edits you make may be overwritten!

*/

#include <cstring>

namespace BinaryData
{

//================== compile.sh ==================
static const unsigned char temp_binary_data_0[] =
"#!/bin/sh\n"
"\n"
"gcc -DTRAINING=1 -Wall -W -O3 -g -I../include denoise.c kiss_fft.c pitch.c celt_lpc.c rnn.c rnn_data.c -o denoise_training -lm\n";

const char* compile_sh = (const char*) temp_binary_data_0;

//================== rnn_train.py ==================
static const unsigned char temp_binary_data_1[] =
"#!/usr/bin/python\n"
"\n"
"from __future__ import print_function\n"
"\n"
"from keras.models import Sequential\n"
"from keras.models import Model\n"
"from keras.layers import Input\n"
"from keras.layers import Dense\n"
"from keras.layers import LSTM\n"
"from keras.layers import GRU\n"
"from keras.layers import SimpleRNN\n"
"from keras.layers import Dropout\n"
"from keras import losses\n"
"import h5py\n"
"\n"
"from keras import backend as K\n"
"import numpy as np\n"
"\n"
"print('Build model...')\n"
"main_input = Input(shape=(None, 22), name='main_input')\n"
"#x = Dense(44, activation='relu')(main_input)\n"
"#x = GRU(44, dropout=0.0, recurrent_dropout=0.0, activation='tanh', recurrent_activation='sigmoid', return_sequences=True)(x)\n"
"x=main_input\n"
"x = GRU(128, activation='tanh', recurrent_activation='sigmoid', return_sequences=True)(x)\n"
"#x = GRU(128, return_sequences=True)(x)\n"
"#x = GRU(22, activation='relu', return_sequences=True)(x)\n"
"x = Dense(22, activation='sigmoid')(x)\n"
"#x = Dense(22, activation='softplus')(x)\n"
"model = Model(inputs=main_input, outputs=x)\n"
"\n"
"batch_size = 32\n"
"\n"
"print('Loading data...')\n"
"with h5py.File('denoise_data.h5', 'r') as hf:\n"
"    all_data = hf['denoise_data'][:]\n"
"print('done.')\n"
"\n"
"window_size = 500\n"
"\n"
"nb_sequences = len(all_data)//window_size\n"
"print(nb_sequences, ' sequences')\n"
"x_train = all_data[:nb_sequences*window_size, :-22]\n"
"x_train = np.reshape(x_train, (nb_sequences, window_size, 22))\n"
"\n"
"y_train = np.copy(all_data[:nb_sequences*window_size, -22:])\n"
"y_train = np.reshape(y_train, (nb_sequences, window_size, 22))\n"
"\n"
"#y_train = -20*np.log10(np.add(y_train, .03));\n"
"\n"
"all_data = 0;\n"
"x_train = x_train.astype('float32')\n"
"y_train = y_train.astype('float32')\n"
"\n"
"print(len(x_train), 'train sequences. x shape =', x_train.shape, 'y shape = ', y_train.shape)\n"
"\n"
"# try using different optimizers and different optimizer configs\n"
"model.compile(loss='mean_squared_error',\n"
"              optimizer='adam',\n"
"              metrics=['binary_accuracy'])\n"
"\n"
"print('Train...')\n"
"model.fit(x_train, y_train,\n"
"          batch_size=batch_size,\n"
"          epochs=200,\n"
"          validation_data=(x_train, y_train))\n"
"model.save(\"newweights.hdf5\")\n";

const char* rnn_train_py = (const char*) temp_binary_data_1;


const char* getNamedResource (const char* resourceNameUTF8, int& numBytes);
const char* getNamedResource (const char* resourceNameUTF8, int& numBytes)
{
    unsigned int hash = 0;

    if (resourceNameUTF8 != nullptr)
        while (*resourceNameUTF8 != 0)
            hash = 31 * hash + (unsigned int) *resourceNameUTF8++;

    switch (hash)
    {
        case 0xdafb07e1:  numBytes = 138; return compile_sh;
        case 0xb064238d:  numBytes = 2047; return rnn_train_py;
        default: break;
    }

    numBytes = 0;
    return nullptr;
}

const char* namedResourceList[] =
{
    "compile_sh",
    "rnn_train_py"
};

const char* originalFilenames[] =
{
    "compile.sh",
    "rnn_train.py"
};

const char* getNamedResourceOriginalFilename (const char* resourceNameUTF8);
const char* getNamedResourceOriginalFilename (const char* resourceNameUTF8)
{
    for (unsigned int i = 0; i < (sizeof (namedResourceList) / sizeof (namedResourceList[0])); ++i)
        if (strcmp (namedResourceList[i], resourceNameUTF8) == 0)
            return originalFilenames[i];

    return nullptr;
}

}
