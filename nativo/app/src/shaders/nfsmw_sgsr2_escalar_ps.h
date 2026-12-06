// Generated with tools/compilar_shader_presentador.py from app/src/shaders/nfsmw_sgsr2_escalar.frag.
#if 0
; SPIR-V
; Version: 1.0
; Generator: Google Shaderc over Glslang; 10
; Bound: 1282
; Schema: 0
               OpCapability Shader
          %1 = OpExtInstImport "GLSL.std.450"
               OpMemoryModel Logical GLSL450
               OpEntryPoint Fragment %4 "main" %gl_FragCoord %1110
               OpExecutionMode %4 OriginUpperLeft
               OpDecorate %_arr_v4float_uint_4 ArrayStride 16
               OpMemberDecorate %_struct_37 0 Offset 0
               OpMemberDecorate %_struct_37 1 Offset 64
               OpMemberDecorate %_struct_37 2 Offset 72
               OpMemberDecorate %_struct_37 3 Offset 80
               OpMemberDecorate %_struct_37 4 Offset 88
               OpMemberDecorate %_struct_37 5 Offset 96
               OpMemberDecorate %_struct_37 6 Offset 104
               OpMemberDecorate %_struct_37 7 Offset 112
               OpMemberDecorate %_struct_37 8 Offset 120
               OpMemberDecorate %_struct_37 9 Offset 128
               OpMemberDecorate %_struct_37 10 Offset 136
               OpMemberDecorate %_struct_37 11 Offset 144
               OpMemberDecorate %_struct_37 12 Offset 148
               OpMemberDecorate %_struct_37 13 Offset 152
               OpMemberDecorate %_struct_37 14 Offset 156
               OpMemberDecorate %_struct_37 15 Offset 160
               OpMemberDecorate %_struct_37 16 Offset 164
               OpMemberDecorate %_struct_37 17 Offset 168
               OpMemberDecorate %_struct_37 18 Offset 172
               OpDecorate %_struct_37 Block
               OpDecorate %39 DescriptorSet 0
               OpDecorate %39 Binding 0
               OpDecorate %gl_FragCoord BuiltIn FragCoord
               OpDecorate %64 RelaxedPrecision
               OpDecorate %64 DescriptorSet 0
               OpDecorate %64 Binding 2
               OpDecorate %65 RelaxedPrecision
               OpDecorate %68 DescriptorSet 0
               OpDecorate %68 Binding 4
               OpDecorate %166 RelaxedPrecision
               OpDecorate %166 DescriptorSet 0
               OpDecorate %166 Binding 1
               OpDecorate %167 RelaxedPrecision
               OpDecorate %171 RelaxedPrecision
               OpDecorate %172 RelaxedPrecision
               OpDecorate %177 RelaxedPrecision
               OpDecorate %183 RelaxedPrecision
               OpDecorate %196 RelaxedPrecision
               OpDecorate %197 RelaxedPrecision
               OpDecorate %201 RelaxedPrecision
               OpDecorate %206 RelaxedPrecision
               OpDecorate %219 RelaxedPrecision
               OpDecorate %220 RelaxedPrecision
               OpDecorate %221 RelaxedPrecision
               OpDecorate %234 RelaxedPrecision
               OpDecorate %238 RelaxedPrecision
               OpDecorate %247 RelaxedPrecision
               OpDecorate %247 DescriptorSet 0
               OpDecorate %247 Binding 3
               OpDecorate %248 RelaxedPrecision
               OpDecorate %259 RelaxedPrecision
               OpDecorate %260 RelaxedPrecision
               OpDecorate %266 RelaxedPrecision
               OpDecorate %270 RelaxedPrecision
               OpDecorate %274 RelaxedPrecision
               OpDecorate %275 RelaxedPrecision
               OpDecorate %282 RelaxedPrecision
               OpDecorate %284 RelaxedPrecision
               OpDecorate %285 RelaxedPrecision
               OpDecorate %286 RelaxedPrecision
               OpDecorate %287 RelaxedPrecision
               OpDecorate %291 RelaxedPrecision
               OpDecorate %297 RelaxedPrecision
               OpDecorate %298 RelaxedPrecision
               OpDecorate %306 RelaxedPrecision
               OpDecorate %328 RelaxedPrecision
               OpDecorate %329 RelaxedPrecision
               OpDecorate %335 RelaxedPrecision
               OpDecorate %339 RelaxedPrecision
               OpDecorate %343 RelaxedPrecision
               OpDecorate %344 RelaxedPrecision
               OpDecorate %351 RelaxedPrecision
               OpDecorate %353 RelaxedPrecision
               OpDecorate %354 RelaxedPrecision
               OpDecorate %355 RelaxedPrecision
               OpDecorate %356 RelaxedPrecision
               OpDecorate %360 RelaxedPrecision
               OpDecorate %366 RelaxedPrecision
               OpDecorate %367 RelaxedPrecision
               OpDecorate %370 RelaxedPrecision
               OpDecorate %373 RelaxedPrecision
               OpDecorate %377 RelaxedPrecision
               OpDecorate %380 RelaxedPrecision
               OpDecorate %383 RelaxedPrecision
               OpDecorate %385 RelaxedPrecision
               OpDecorate %388 RelaxedPrecision
               OpDecorate %400 RelaxedPrecision
               OpDecorate %401 RelaxedPrecision
               OpDecorate %408 RelaxedPrecision
               OpDecorate %412 RelaxedPrecision
               OpDecorate %416 RelaxedPrecision
               OpDecorate %417 RelaxedPrecision
               OpDecorate %424 RelaxedPrecision
               OpDecorate %426 RelaxedPrecision
               OpDecorate %427 RelaxedPrecision
               OpDecorate %428 RelaxedPrecision
               OpDecorate %429 RelaxedPrecision
               OpDecorate %433 RelaxedPrecision
               OpDecorate %439 RelaxedPrecision
               OpDecorate %440 RelaxedPrecision
               OpDecorate %443 RelaxedPrecision
               OpDecorate %446 RelaxedPrecision
               OpDecorate %450 RelaxedPrecision
               OpDecorate %453 RelaxedPrecision
               OpDecorate %458 RelaxedPrecision
               OpDecorate %461 RelaxedPrecision
               OpDecorate %471 RelaxedPrecision
               OpDecorate %472 RelaxedPrecision
               OpDecorate %480 RelaxedPrecision
               OpDecorate %484 RelaxedPrecision
               OpDecorate %485 RelaxedPrecision
               OpDecorate %492 RelaxedPrecision
               OpDecorate %494 RelaxedPrecision
               OpDecorate %495 RelaxedPrecision
               OpDecorate %496 RelaxedPrecision
               OpDecorate %497 RelaxedPrecision
               OpDecorate %501 RelaxedPrecision
               OpDecorate %507 RelaxedPrecision
               OpDecorate %508 RelaxedPrecision
               OpDecorate %511 RelaxedPrecision
               OpDecorate %514 RelaxedPrecision
               OpDecorate %518 RelaxedPrecision
               OpDecorate %521 RelaxedPrecision
               OpDecorate %526 RelaxedPrecision
               OpDecorate %529 RelaxedPrecision
               OpDecorate %540 RelaxedPrecision
               OpDecorate %541 RelaxedPrecision
               OpDecorate %547 RelaxedPrecision
               OpDecorate %551 RelaxedPrecision
               OpDecorate %555 RelaxedPrecision
               OpDecorate %556 RelaxedPrecision
               OpDecorate %563 RelaxedPrecision
               OpDecorate %565 RelaxedPrecision
               OpDecorate %566 RelaxedPrecision
               OpDecorate %567 RelaxedPrecision
               OpDecorate %568 RelaxedPrecision
               OpDecorate %572 RelaxedPrecision
               OpDecorate %578 RelaxedPrecision
               OpDecorate %579 RelaxedPrecision
               OpDecorate %582 RelaxedPrecision
               OpDecorate %585 RelaxedPrecision
               OpDecorate %589 RelaxedPrecision
               OpDecorate %592 RelaxedPrecision
               OpDecorate %597 RelaxedPrecision
               OpDecorate %600 RelaxedPrecision
               OpDecorate %888 RelaxedPrecision
               OpDecorate %891 RelaxedPrecision
               OpDecorate %894 RelaxedPrecision
               OpDecorate %899 RelaxedPrecision
               OpDecorate %900 RelaxedPrecision
               OpDecorate %901 RelaxedPrecision
               OpDecorate %938 RelaxedPrecision
               OpDecorate %940 RelaxedPrecision
               OpDecorate %941 RelaxedPrecision
               OpDecorate %955 RelaxedPrecision
               OpDecorate %963 RelaxedPrecision
               OpDecorate %964 RelaxedPrecision
               OpDecorate %973 RelaxedPrecision
               OpDecorate %974 RelaxedPrecision
               OpDecorate %984 RelaxedPrecision
               OpDecorate %988 RelaxedPrecision
               OpDecorate %992 RelaxedPrecision
               OpDecorate %996 RelaxedPrecision
               OpDecorate %1000 RelaxedPrecision
               OpDecorate %1003 RelaxedPrecision
               OpDecorate %1006 RelaxedPrecision
               OpDecorate %1016 RelaxedPrecision
               OpDecorate %1034 RelaxedPrecision
               OpDecorate %1041 RelaxedPrecision
               OpDecorate %1049 RelaxedPrecision
               OpDecorate %1050 RelaxedPrecision
               OpDecorate %1051 RelaxedPrecision
               OpDecorate %1055 RelaxedPrecision
               OpDecorate %1060 RelaxedPrecision
               OpDecorate %1097 RelaxedPrecision
               OpDecorate %1103 RelaxedPrecision
               OpDecorate %1110 RelaxedPrecision
               OpDecorate %1110 Location 0
               OpDecorate %1113 RelaxedPrecision
               OpDecorate %1114 RelaxedPrecision
               OpDecorate %1115 RelaxedPrecision
               OpDecorate %1116 RelaxedPrecision
               OpDecorate %1117 RelaxedPrecision
               OpDecorate %1124 RelaxedPrecision
               OpDecorate %1127 RelaxedPrecision
               OpDecorate %1131 RelaxedPrecision
               OpDecorate %1134 RelaxedPrecision
               OpDecorate %1141 RelaxedPrecision
               OpDecorate %1144 RelaxedPrecision
               OpDecorate %1148 RelaxedPrecision
               OpDecorate %1151 RelaxedPrecision
               OpDecorate %1158 RelaxedPrecision
               OpDecorate %1161 RelaxedPrecision
               OpDecorate %1165 RelaxedPrecision
               OpDecorate %1168 RelaxedPrecision
               OpDecorate %1175 RelaxedPrecision
               OpDecorate %1178 RelaxedPrecision
               OpDecorate %1182 RelaxedPrecision
               OpDecorate %1185 RelaxedPrecision
               OpDecorate %1192 RelaxedPrecision
               OpDecorate %1195 RelaxedPrecision
               OpDecorate %1199 RelaxedPrecision
               OpDecorate %1202 RelaxedPrecision
               OpDecorate %1247 RelaxedPrecision
               OpDecorate %1279 RelaxedPrecision
               OpDecorate %1281 RelaxedPrecision
       %void = OpTypeVoid
          %3 = OpTypeFunction %void
      %float = OpTypeFloat 32
    %float_1 = OpConstant %float 1
 %float_0_75 = OpConstant %float 0.75
    %v4float = OpTypeVector %float 4
       %uint = OpTypeInt 32 0
     %uint_4 = OpConstant %uint 4
%_arr_v4float_uint_4 = OpTypeArray %v4float %uint_4
    %v2float = OpTypeVector %float 2
 %_struct_37 = OpTypeStruct %_arr_v4float_uint_4 %v2float %v2float %v2float %v2float %v2float %v2float %v2float %v2float %v2float %v2float %float %float %float %float %float %float %float %float
%_ptr_Uniform__struct_37 = OpTypePointer Uniform %_struct_37
         %39 = OpVariable %_ptr_Uniform__struct_37 Uniform
        %int = OpTypeInt 32 1
      %int_6 = OpConstant %int 6
     %uint_0 = OpConstant %uint 0
%_ptr_Uniform_float = OpTypePointer Uniform %float
     %uint_1 = OpConstant %uint 1
%_ptr_Input_v4float = OpTypePointer Input %v4float
%gl_FragCoord = OpVariable %_ptr_Input_v4float Input
      %int_4 = OpConstant %int 4
%_ptr_Uniform_v2float = OpTypePointer Uniform %v2float
         %62 = OpTypeImage %float 2D 0 0 0 1 Unknown
%_ptr_UniformConstant_62 = OpTypePointer UniformConstant %62
         %64 = OpVariable %_ptr_UniformConstant_62 UniformConstant
         %66 = OpTypeSampler
%_ptr_UniformConstant_66 = OpTypePointer UniformConstant %66
         %68 = OpVariable %_ptr_UniformConstant_66 UniformConstant
         %70 = OpTypeSampledImage %62
    %float_0 = OpConstant %float 0
%float_0_00999999978 = OpConstant %float 0.00999999978
       %bool = OpTypeBool
  %float_0_5 = OpConstant %float 0.5
         %88 = OpConstantComposite %v2float %float_0 %float_0
      %int_5 = OpConstant %int 5
      %v2int = OpTypeVector %int 2
      %int_1 = OpConstant %int 1
        %101 = OpConstantComposite %v2int %int_1 %int_1
      %int_3 = OpConstant %int 3
    %v3float = OpTypeVector %float 3
 %float_n0_5 = OpConstant %float -0.5
        %166 = OpVariable %_ptr_UniformConstant_62 UniformConstant
     %v3bool = OpTypeVector %bool 3
%float_0_300000012 = OpConstant %float 0.300000012
 %float_0_25 = OpConstant %float 0.25
      %int_2 = OpConstant %int 2
   %float_n2 = OpConstant %float -2
   %float_n3 = OpConstant %float -3
%float_0_0199999996 = OpConstant %float 0.0199999996
        %223 = OpConstantComposite %v3float %float_0 %float_0 %float_0
        %229 = OpConstantComposite %v2float %float_0_5 %float_0_5
        %247 = OpVariable %_ptr_UniformConstant_62 UniformConstant
      %int_0 = OpConstant %int 0
        %253 = OpConstantComposite %v2int %int_0 %int_1
        %255 = OpConstantComposite %v2int %int_0 %int_0
        %265 = OpConstantComposite %v2float %float_0 %float_1
        %323 = OpConstantComposite %v2int %int_1 %int_0
        %334 = OpConstantComposite %v2float %float_1 %float_0
     %int_n1 = OpConstant %int -1
        %395 = OpConstantComposite %v2int %int_n1 %int_0
   %float_n1 = OpConstant %float -1
        %407 = OpConstantComposite %v2float %float_n1 %float_0
        %535 = OpConstantComposite %v2int %int_0 %int_n1
        %546 = OpConstantComposite %v2float %float_0 %float_n1
%float_9_99999997en07 = OpConstant %float 9.99999997e-07
%float_0_200000003 = OpConstant %float 0.200000003
%float_0_600000024 = OpConstant %float 0.600000024
%float_0_075000003 = OpConstant %float 0.075000003
        %937 = OpConstantComposite %v3float %float_0_075000003 %float_0_075000003 %float_0_075000003
%float_0_333333343 = OpConstant %float 0.333333343
   %float_10 = OpConstant %float 10
%float_0_0500000007 = OpConstant %float 0.0500000007
     %int_12 = OpConstant %int 12
%float_0_100000001 = OpConstant %float 0.100000001
%float_1_19200003en07 = OpConstant %float 1.19200003e-07
     %int_13 = OpConstant %int 13
%_ptr_Output_v4float = OpTypePointer Output %v4float
       %1110 = OpVariable %_ptr_Output_v4float Output
       %1112 = OpConstantComposite %v3float %float_1 %float_1 %float_1
       %1273 = OpConstantNull %v3float
%float_3_33333349 = OpConstant %float 3.33333349
          %4 = OpFunction %void None %3
          %5 = OpLabel
         %44 = OpAccessChain %_ptr_Uniform_float %39 %int_6 %uint_0
         %45 = OpLoad %float %44
         %48 = OpAccessChain %_ptr_Uniform_float %39 %int_6 %uint_1
         %49 = OpLoad %float %48
         %54 = OpLoad %v4float %gl_FragCoord
         %55 = OpVectorShuffle %v2float %54 %54 0 1
         %58 = OpAccessChain %_ptr_Uniform_v2float %39 %int_4
         %59 = OpLoad %v2float %58
         %60 = OpFMul %v2float %55 %59
         %65 = OpLoad %62 %64
         %69 = OpLoad %66 %68
         %71 = OpSampledImage %70 %65 %69
         %74 = OpImageSampleExplicitLod %v4float %71 %60 Lod %float_0
         %76 = OpCompositeExtract %float %74 3
         %79 = OpFOrdGreaterThan %bool %76 %float_0_00999999978
         %80 = OpSelect %float %79 %float_1 %float_0
         %84 = OpFOrdGreaterThan %bool %80 %float_0_5
               OpSelectionMerge %87 None
               OpBranchConditional %84 %86 %89
         %89 = OpLabel
         %91 = OpAccessChain %_ptr_Uniform_v2float %39 %int_5
         %92 = OpLoad %v2float %91
               OpBranch %87
         %86 = OpLabel
               OpBranch %87
         %87 = OpLabel
       %1237 = OpPhi %v2float %92 %89 %88 %86
         %98 = OpAccessChain %_ptr_Uniform_v2float %39 %int_1
         %99 = OpLoad %v2float %98
        %100 = OpConvertFToS %v2int %99
        %102 = OpISub %v2int %100 %101
        %105 = OpCompositeExtract %float %60 0
        %107 = OpCompositeExtract %float %1237 0
        %109 = OpAccessChain %_ptr_Uniform_float %39 %int_3 %uint_0
        %110 = OpLoad %float %109
        %112 = OpExtInst %float %1 Fma %107 %110 %105
        %113 = OpExtInst %float %1 FClamp %112 %float_0 %float_1
        %116 = OpCompositeExtract %float %60 1
        %118 = OpCompositeExtract %float %1237 1
        %119 = OpAccessChain %_ptr_Uniform_float %39 %int_3 %uint_1
        %120 = OpLoad %float %119
        %122 = OpExtInst %float %1 Fma %118 %120 %116
        %123 = OpExtInst %float %1 FClamp %122 %float_0 %float_1
       %1272 = OpCompositeConstruct %v2float %113 %123
        %129 = OpFMul %v2float %1272 %99
        %130 = OpConvertFToS %v2int %129
        %136 = OpSampledImage %70 %65 %69
        %138 = OpImageSampleExplicitLod %v4float %136 %1272 Lod %float_0
        %142 = OpVectorShuffle %v2float %138 %1273 0 1
        %146 = OpCompositeExtract %float %138 0
        %150 = OpExtInst %float %1 Fma %float_n0_5 %146 %105
        %151 = OpExtInst %float %1 FClamp %150 %float_0 %float_1
        %154 = OpCompositeExtract %float %138 1
        %158 = OpExtInst %float %1 Fma %float_0_5 %154 %116
        %159 = OpExtInst %float %1 FClamp %158 %float_0 %float_1
       %1274 = OpCompositeConstruct %v2float %151 %159
        %164 = OpCompositeExtract %float %138 2
        %167 = OpLoad %62 %166
        %169 = OpSampledImage %70 %167 %69
        %171 = OpImageSampleExplicitLod %v4float %169 %1274 Lod %float_0
        %172 = OpVectorShuffle %v3float %171 %171 0 1 2
        %177 = OpIsNan %v3bool %172
        %178 = OpAny %bool %177
        %179 = OpLogicalNot %bool %178
               OpSelectionMerge %181 None
               OpBranchConditional %179 %180 %181
        %180 = OpLabel
        %183 = OpIsInf %v3bool %172
        %184 = OpAny %bool %183
               OpBranch %181
        %181 = OpLabel
        %185 = OpPhi %bool %178 %87 %184 %180
        %196 = OpExtInst %float %1 Fma %float_0_300000012 %45 %float_0_300000012
        %197 = OpExtInst %float %1 FMax %float_1 %196
        %201 = OpFMul %float %float_0_25 %164
        %206 = OpExtInst %float %1 FMix %45 %197 %201
        %210 = OpAccessChain %_ptr_Uniform_v2float %39 %int_2
        %211 = OpLoad %v2float %210
        %212 = OpFMul %v2float %142 %211
        %213 = OpExtInst %float %1 Length %212
        %219 = OpFMul %float %213 %float_0_0199999996
        %220 = OpExtInst %float %1 FClamp %219 %float_0 %float_1
        %221 = OpExtInst %float %1 FMix %float_n2 %float_n3 %220
        %228 = OpConvertSToF %v2float %130
        %230 = OpFAdd %v2float %228 %229
        %232 = OpFSub %v2float %230 %1237
        %234 = OpFMul %float %206 %float_0_5
        %238 = OpFMul %float %234 %234
       %1275 = OpFNegate %v2float %60
        %245 = OpExtInst %v2float %1 Fma %1275 %99 %232
        %248 = OpLoad %62 %247
        %250 = OpSampledImage %70 %248 %69
        %254 = OpIAdd %v2int %130 %253
        %257 = OpExtInst %v2int %1 SClamp %254 %255 %102
        %258 = OpImage %62 %250
        %259 = OpImageFetch %v4float %258 %257 Lod %int_0
        %260 = OpVectorShuffle %v3float %259 %259 0 1 2
        %266 = OpFAdd %v2float %245 %265
        %270 = OpDot %float %266 %266
        %274 = OpFMul %float %270 %238
        %275 = OpExtInst %float %1 FClamp %274 %float_0 %float_1
       %1124 = OpFSub %float %275 %float_1
       %1127 = OpFMul %float %1124 %1124
       %1131 = OpExtInst %float %1 Fma %float_0_75 %1124 %1127
       %1134 = OpFMul %float %1131 %1127
        %282 = OpVectorTimesScalar %v3float %260 %1134
        %284 = OpCompositeExtract %float %282 0
        %285 = OpCompositeExtract %float %282 1
        %286 = OpCompositeExtract %float %282 2
        %287 = OpCompositeConstruct %v4float %284 %285 %286 %1134
        %291 = OpExtInst %float %1 FAbs %1134
        %297 = OpFMul %float %270 %221
        %298 = OpExtInst %float %1 Exp %297
        %306 = OpVectorTimesScalar %v3float %260 %298
        %321 = OpSampledImage %70 %248 %69
        %324 = OpIAdd %v2int %130 %323
        %326 = OpExtInst %v2int %1 SClamp %324 %255 %102
        %327 = OpImage %62 %321
        %328 = OpImageFetch %v4float %327 %326 Lod %int_0
        %329 = OpVectorShuffle %v3float %328 %328 0 1 2
        %335 = OpFAdd %v2float %245 %334
        %339 = OpDot %float %335 %335
        %343 = OpFMul %float %339 %238
        %344 = OpExtInst %float %1 FClamp %343 %float_0 %float_1
       %1141 = OpFSub %float %344 %float_1
       %1144 = OpFMul %float %1141 %1141
       %1148 = OpExtInst %float %1 Fma %float_0_75 %1141 %1144
       %1151 = OpFMul %float %1148 %1144
        %351 = OpVectorTimesScalar %v3float %329 %1151
        %353 = OpCompositeExtract %float %351 0
        %354 = OpCompositeExtract %float %351 1
        %355 = OpCompositeExtract %float %351 2
        %356 = OpCompositeConstruct %v4float %353 %354 %355 %1151
        %358 = OpFAdd %v4float %287 %356
        %360 = OpExtInst %float %1 FAbs %1151
        %362 = OpFAdd %float %291 %360
        %366 = OpFMul %float %339 %221
        %367 = OpExtInst %float %1 Exp %366
        %370 = OpExtInst %v3float %1 FMin %260 %329
        %373 = OpExtInst %v3float %1 FMax %260 %329
        %377 = OpVectorTimesScalar %v3float %329 %367
        %380 = OpFAdd %v3float %306 %377
        %383 = OpFMul %v3float %329 %377
        %385 = OpExtInst %v3float %1 Fma %260 %306 %383
        %388 = OpFAdd %float %298 %367
        %392 = OpSampledImage %70 %248 %69
        %396 = OpIAdd %v2int %130 %395
        %398 = OpExtInst %v2int %1 SClamp %396 %255 %102
        %399 = OpImage %62 %392
        %400 = OpImageFetch %v4float %399 %398 Lod %int_0
        %401 = OpVectorShuffle %v3float %400 %400 0 1 2
        %408 = OpFAdd %v2float %245 %407
        %412 = OpDot %float %408 %408
        %416 = OpFMul %float %412 %238
        %417 = OpExtInst %float %1 FClamp %416 %float_0 %float_1
       %1158 = OpFSub %float %417 %float_1
       %1161 = OpFMul %float %1158 %1158
       %1165 = OpExtInst %float %1 Fma %float_0_75 %1158 %1161
       %1168 = OpFMul %float %1165 %1161
        %424 = OpVectorTimesScalar %v3float %401 %1168
        %426 = OpCompositeExtract %float %424 0
        %427 = OpCompositeExtract %float %424 1
        %428 = OpCompositeExtract %float %424 2
        %429 = OpCompositeConstruct %v4float %426 %427 %428 %1168
        %431 = OpFAdd %v4float %358 %429
        %433 = OpExtInst %float %1 FAbs %1168
        %435 = OpFAdd %float %362 %433
        %439 = OpFMul %float %412 %221
        %440 = OpExtInst %float %1 Exp %439
        %443 = OpExtInst %v3float %1 FMin %370 %401
        %446 = OpExtInst %v3float %1 FMax %373 %401
        %450 = OpVectorTimesScalar %v3float %401 %440
        %453 = OpFAdd %v3float %380 %450
        %458 = OpExtInst %v3float %1 Fma %401 %450 %385
        %461 = OpFAdd %float %388 %440
        %465 = OpSampledImage %70 %248 %69
        %469 = OpExtInst %v2int %1 SClamp %130 %255 %102
        %470 = OpImage %62 %465
        %471 = OpImageFetch %v4float %470 %469 Lod %int_0
        %472 = OpVectorShuffle %v3float %471 %471 0 1 2
        %480 = OpDot %float %245 %245
        %484 = OpFMul %float %480 %238
        %485 = OpExtInst %float %1 FClamp %484 %float_0 %float_1
       %1175 = OpFSub %float %485 %float_1
       %1178 = OpFMul %float %1175 %1175
       %1182 = OpExtInst %float %1 Fma %float_0_75 %1175 %1178
       %1185 = OpFMul %float %1182 %1178
        %492 = OpVectorTimesScalar %v3float %472 %1185
        %494 = OpCompositeExtract %float %492 0
        %495 = OpCompositeExtract %float %492 1
        %496 = OpCompositeExtract %float %492 2
        %497 = OpCompositeConstruct %v4float %494 %495 %496 %1185
        %499 = OpFAdd %v4float %431 %497
        %501 = OpExtInst %float %1 FAbs %1185
        %503 = OpFAdd %float %435 %501
        %507 = OpFMul %float %480 %221
        %508 = OpExtInst %float %1 Exp %507
        %511 = OpExtInst %v3float %1 FMin %443 %472
        %514 = OpExtInst %v3float %1 FMax %446 %472
        %518 = OpVectorTimesScalar %v3float %472 %508
        %521 = OpFAdd %v3float %453 %518
        %526 = OpExtInst %v3float %1 Fma %472 %518 %458
        %529 = OpFAdd %float %461 %508
        %533 = OpSampledImage %70 %248 %69
        %536 = OpIAdd %v2int %130 %535
        %538 = OpExtInst %v2int %1 SClamp %536 %255 %102
        %539 = OpImage %62 %533
        %540 = OpImageFetch %v4float %539 %538 Lod %int_0
        %541 = OpVectorShuffle %v3float %540 %540 0 1 2
        %547 = OpFAdd %v2float %245 %546
        %551 = OpDot %float %547 %547
        %555 = OpFMul %float %551 %238
        %556 = OpExtInst %float %1 FClamp %555 %float_0 %float_1
       %1192 = OpFSub %float %556 %float_1
       %1195 = OpFMul %float %1192 %1192
       %1199 = OpExtInst %float %1 Fma %float_0_75 %1192 %1195
       %1202 = OpFMul %float %1199 %1195
        %563 = OpVectorTimesScalar %v3float %541 %1202
        %565 = OpCompositeExtract %float %563 0
        %566 = OpCompositeExtract %float %563 1
        %567 = OpCompositeExtract %float %563 2
        %568 = OpCompositeConstruct %v4float %565 %566 %567 %1202
        %570 = OpFAdd %v4float %499 %568
        %572 = OpExtInst %float %1 FAbs %1202
        %574 = OpFAdd %float %503 %572
        %578 = OpFMul %float %551 %221
        %579 = OpExtInst %float %1 Exp %578
        %582 = OpExtInst %v3float %1 FMin %511 %541
        %585 = OpExtInst %v3float %1 FMax %514 %541
        %589 = OpVectorTimesScalar %v3float %541 %579
        %592 = OpFAdd %v3float %521 %589
        %597 = OpExtInst %v3float %1 Fma %541 %589 %526
        %600 = OpFAdd %float %529 %579
        %888 = OpFDiv %float %float_1 %600
        %891 = OpVectorTimesScalar %v3float %592 %888
        %894 = OpVectorTimesScalar %v3float %597 %888
       %1276 = OpFNegate %v3float %891
        %899 = OpExtInst %v3float %1 Fma %1276 %891 %894
        %900 = OpExtInst %v3float %1 FAbs %899
        %901 = OpExtInst %v3float %1 Sqrt %900
        %904 = OpCompositeExtract %float %570 3
        %905 = OpExtInst %float %1 FAbs %904
        %908 = OpExtInst %float %1 FMax %574 %float_9_99999997en07
        %909 = OpFDiv %float %905 %908
        %913 = OpFOrdGreaterThan %bool %909 %float_0_200000003
               OpSelectionMerge %916 None
               OpBranchConditional %913 %915 %923
        %923 = OpLabel
               OpBranch %916
        %915 = OpLabel
        %918 = OpVectorShuffle %v3float %570 %570 0 1 2
        %921 = OpCompositeConstruct %v3float %904 %904 %904
        %922 = OpFDiv %v3float %918 %921
               OpBranch %916
        %916 = OpLabel
       %1241 = OpPhi %v3float %891 %923 %922 %915
        %931 = OpExtInst %float %1 SmoothStep %float_0_200000003 %float_0_600000024 %909
        %932 = OpCompositeConstruct %v3float %931 %931 %931
        %933 = OpExtInst %v3float %1 FMix %891 %1241 %932
        %938 = OpFSub %v3float %582 %937
        %940 = OpFAdd %v3float %585 %937
        %941 = OpExtInst %v3float %1 FClamp %933 %938 %940
        %943 = OpCompositeExtract %float %941 0
        %945 = OpCompositeExtract %float %941 1
        %947 = OpCompositeExtract %float %941 2
        %951 = OpFMul %float %904 %float_0_333333343
       %1277 = OpCompositeConstruct %v4float %943 %945 %947 %951
        %955 = OpFSub %float %float_1 %164
        %961 = OpFMul %float %904 %float_3_33333349
        %963 = OpFMul %float %float_10 %213
        %964 = OpExtInst %float %1 FClamp %963 %float_0 %float_1
        %965 = OpExtInst %float %1 FMix %955 %961 %964
        %966 = OpExtInst %float %1 FMin %955 %965
        %973 = OpFMul %float %213 %float_0_0500000007
        %974 = OpExtInst %float %1 FClamp %973 %float_0 %float_1
        %975 = OpExtInst %float %1 FMix %966 %951 %974
        %976 = OpExtInst %float %1 FMin %966 %975
        %984 = OpExtInst %float %1 FMax %164 %974
        %988 = OpExtInst %float %1 FMix %49 %float_1 %984
        %992 = OpVectorTimesScalar %v3float %901 %988
        %996 = OpFSub %v3float %891 %992
       %1000 = OpFAdd %v3float %891 %992
       %1003 = OpExtInst %v3float %1 FMin %585 %1000
       %1006 = OpExtInst %v3float %1 FMax %582 %996
               OpSelectionMerge %1009 None
               OpBranchConditional %185 %1008 %1009
       %1008 = OpLabel
       %1011 = OpVectorShuffle %v3float %1277 %1277 0 1 2
               OpBranch %1009
       %1009 = OpLabel
       %1247 = OpPhi %v3float %172 %916 %1011 %1008
       %1016 = OpExtInst %v3float %1 FClamp %1247 %1006 %1003
       %1019 = OpAccessChain %_ptr_Uniform_float %39 %int_12
       %1020 = OpLoad %float %1019
       %1023 = OpExtInst %float %1 FAbs %146
       %1026 = OpExtInst %float %1 FAbs %154
       %1027 = OpFAdd %float %1023 %1026
       %1028 = OpFOrdGreaterThan %bool %1027 %float_9_99999997en07
       %1279 = OpSelect %float %1028 %float_0 %1020
       %1034 = OpFOrdGreaterThan %v3bool %1006 %1247
       %1035 = OpAny %bool %1034
       %1036 = OpLogicalNot %bool %1035
               OpSelectionMerge %1038 None
               OpBranchConditional %1036 %1037 %1038
       %1037 = OpLabel
       %1041 = OpFOrdGreaterThan %v3bool %1247 %1003
       %1042 = OpAny %bool %1041
               OpBranch %1038
       %1038 = OpLabel
       %1043 = OpPhi %bool %1035 %1009 %1042 %1037
       %1045 = OpSelect %float %1043 %1279 %float_1
       %1049 = OpExtInst %float %1 FClamp %1045 %float_0 %float_1
       %1050 = OpCompositeConstruct %v3float %1049 %1049 %1049
       %1051 = OpExtInst %v3float %1 FMix %1016 %1247 %1050
       %1055 = OpExtInst %float %1 FMin %976 %float_0_100000001
       %1060 = OpExtInst %float %1 FMix %1055 %976 %1049
       %1066 = OpExtInst %float %1 Fma %904 %float_0_333333343 %1060
       %1067 = OpExtInst %float %1 FMax %float_1_19200003en07 %1066
       %1072 = OpFDiv %float %951 %1067
       %1074 = OpAccessChain %_ptr_Uniform_float %39 %int_13
       %1075 = OpLoad %float %1074
       %1076 = OpFAdd %float %1072 %1075
       %1078 = OpFAdd %float %1076 %80
       %1079 = OpExtInst %float %1 FClamp %1078 %float_0 %float_1
       %1082 = OpFOrdGreaterThanEqual %bool %1079 %float_1
               OpSelectionMerge %1085 None
               OpBranchConditional %1082 %1084 %1088
       %1088 = OpLabel
       %1091 = OpVectorShuffle %v3float %1277 %1277 0 1 2
       %1093 = OpCompositeConstruct %v3float %1079 %1079 %1079
       %1094 = OpExtInst %v3float %1 FMix %1051 %1091 %1093
               OpBranch %1085
       %1084 = OpLabel
       %1087 = OpVectorShuffle %v3float %1277 %1277 0 1 2
               OpBranch %1085
       %1085 = OpLabel
       %1264 = OpPhi %v3float %1094 %1088 %1087 %1084
       %1097 = OpIsNan %v3bool %1264
       %1098 = OpAny %bool %1097
       %1099 = OpLogicalNot %bool %1098
               OpSelectionMerge %1101 None
               OpBranchConditional %1099 %1100 %1101
       %1100 = OpLabel
       %1103 = OpIsInf %v3bool %1264
       %1104 = OpAny %bool %1103
               OpBranch %1101
       %1101 = OpLabel
       %1105 = OpPhi %bool %1098 %1085 %1104 %1100
       %1280 = OpCompositeConstruct %v3bool %1105 %1105 %1105
       %1281 = OpSelect %v3float %1280 %891 %1264
       %1113 = OpExtInst %v3float %1 FClamp %1281 %223 %1112
       %1114 = OpCompositeExtract %float %1113 0
       %1115 = OpCompositeExtract %float %1113 1
       %1116 = OpCompositeExtract %float %1113 2
       %1117 = OpCompositeConstruct %v4float %1114 %1115 %1116 %float_1
               OpStore %1110 %1117
               OpReturn
               OpFunctionEnd
#endif

const uint32_t nfsmw_sgsr2_escalar_ps[] = {
    0x07230203, 0x00010000, 0x000D000A, 0x00000502, 0x00000000, 0x00020011, 0x00000001, 0x0006000B,
    0x00000001, 0x4C534C47, 0x6474732E, 0x3035342E, 0x00000000, 0x0003000E, 0x00000000, 0x00000001,
    0x0007000F, 0x00000004, 0x00000004, 0x6E69616D, 0x00000000, 0x00000035, 0x00000456, 0x00030010,
    0x00000004, 0x00000007, 0x00040047, 0x00000023, 0x00000006, 0x00000010, 0x00050048, 0x00000025,
    0x00000000, 0x00000023, 0x00000000, 0x00050048, 0x00000025, 0x00000001, 0x00000023, 0x00000040,
    0x00050048, 0x00000025, 0x00000002, 0x00000023, 0x00000048, 0x00050048, 0x00000025, 0x00000003,
    0x00000023, 0x00000050, 0x00050048, 0x00000025, 0x00000004, 0x00000023, 0x00000058, 0x00050048,
    0x00000025, 0x00000005, 0x00000023, 0x00000060, 0x00050048, 0x00000025, 0x00000006, 0x00000023,
    0x00000068, 0x00050048, 0x00000025, 0x00000007, 0x00000023, 0x00000070, 0x00050048, 0x00000025,
    0x00000008, 0x00000023, 0x00000078, 0x00050048, 0x00000025, 0x00000009, 0x00000023, 0x00000080,
    0x00050048, 0x00000025, 0x0000000A, 0x00000023, 0x00000088, 0x00050048, 0x00000025, 0x0000000B,
    0x00000023, 0x00000090, 0x00050048, 0x00000025, 0x0000000C, 0x00000023, 0x00000094, 0x00050048,
    0x00000025, 0x0000000D, 0x00000023, 0x00000098, 0x00050048, 0x00000025, 0x0000000E, 0x00000023,
    0x0000009C, 0x00050048, 0x00000025, 0x0000000F, 0x00000023, 0x000000A0, 0x00050048, 0x00000025,
    0x00000010, 0x00000023, 0x000000A4, 0x00050048, 0x00000025, 0x00000011, 0x00000023, 0x000000A8,
    0x00050048, 0x00000025, 0x00000012, 0x00000023, 0x000000AC, 0x00030047, 0x00000025, 0x00000002,
    0x00040047, 0x00000027, 0x00000022, 0x00000000, 0x00040047, 0x00000027, 0x00000021, 0x00000000,
    0x00040047, 0x00000035, 0x0000000B, 0x0000000F, 0x00030047, 0x00000040, 0x00000000, 0x00040047,
    0x00000040, 0x00000022, 0x00000000, 0x00040047, 0x00000040, 0x00000021, 0x00000002, 0x00030047,
    0x00000041, 0x00000000, 0x00040047, 0x00000044, 0x00000022, 0x00000000, 0x00040047, 0x00000044,
    0x00000021, 0x00000004, 0x00030047, 0x000000A6, 0x00000000, 0x00040047, 0x000000A6, 0x00000022,
    0x00000000, 0x00040047, 0x000000A6, 0x00000021, 0x00000001, 0x00030047, 0x000000A7, 0x00000000,
    0x00030047, 0x000000AB, 0x00000000, 0x00030047, 0x000000AC, 0x00000000, 0x00030047, 0x000000B1,
    0x00000000, 0x00030047, 0x000000B7, 0x00000000, 0x00030047, 0x000000C4, 0x00000000, 0x00030047,
    0x000000C5, 0x00000000, 0x00030047, 0x000000C9, 0x00000000, 0x00030047, 0x000000CE, 0x00000000,
    0x00030047, 0x000000DB, 0x00000000, 0x00030047, 0x000000DC, 0x00000000, 0x00030047, 0x000000DD,
    0x00000000, 0x00030047, 0x000000EA, 0x00000000, 0x00030047, 0x000000EE, 0x00000000, 0x00030047,
    0x000000F7, 0x00000000, 0x00040047, 0x000000F7, 0x00000022, 0x00000000, 0x00040047, 0x000000F7,
    0x00000021, 0x00000003, 0x00030047, 0x000000F8, 0x00000000, 0x00030047, 0x00000103, 0x00000000,
    0x00030047, 0x00000104, 0x00000000, 0x00030047, 0x0000010A, 0x00000000, 0x00030047, 0x0000010E,
    0x00000000, 0x00030047, 0x00000112, 0x00000000, 0x00030047, 0x00000113, 0x00000000, 0x00030047,
    0x0000011A, 0x00000000, 0x00030047, 0x0000011C, 0x00000000, 0x00030047, 0x0000011D, 0x00000000,
    0x00030047, 0x0000011E, 0x00000000, 0x00030047, 0x0000011F, 0x00000000, 0x00030047, 0x00000123,
    0x00000000, 0x00030047, 0x00000129, 0x00000000, 0x00030047, 0x0000012A, 0x00000000, 0x00030047,
    0x00000132, 0x00000000, 0x00030047, 0x00000148, 0x00000000, 0x00030047, 0x00000149, 0x00000000,
    0x00030047, 0x0000014F, 0x00000000, 0x00030047, 0x00000153, 0x00000000, 0x00030047, 0x00000157,
    0x00000000, 0x00030047, 0x00000158, 0x00000000, 0x00030047, 0x0000015F, 0x00000000, 0x00030047,
    0x00000161, 0x00000000, 0x00030047, 0x00000162, 0x00000000, 0x00030047, 0x00000163, 0x00000000,
    0x00030047, 0x00000164, 0x00000000, 0x00030047, 0x00000168, 0x00000000, 0x00030047, 0x0000016E,
    0x00000000, 0x00030047, 0x0000016F, 0x00000000, 0x00030047, 0x00000172, 0x00000000, 0x00030047,
    0x00000175, 0x00000000, 0x00030047, 0x00000179, 0x00000000, 0x00030047, 0x0000017C, 0x00000000,
    0x00030047, 0x0000017F, 0x00000000, 0x00030047, 0x00000181, 0x00000000, 0x00030047, 0x00000184,
    0x00000000, 0x00030047, 0x00000190, 0x00000000, 0x00030047, 0x00000191, 0x00000000, 0x00030047,
    0x00000198, 0x00000000, 0x00030047, 0x0000019C, 0x00000000, 0x00030047, 0x000001A0, 0x00000000,
    0x00030047, 0x000001A1, 0x00000000, 0x00030047, 0x000001A8, 0x00000000, 0x00030047, 0x000001AA,
    0x00000000, 0x00030047, 0x000001AB, 0x00000000, 0x00030047, 0x000001AC, 0x00000000, 0x00030047,
    0x000001AD, 0x00000000, 0x00030047, 0x000001B1, 0x00000000, 0x00030047, 0x000001B7, 0x00000000,
    0x00030047, 0x000001B8, 0x00000000, 0x00030047, 0x000001BB, 0x00000000, 0x00030047, 0x000001BE,
    0x00000000, 0x00030047, 0x000001C2, 0x00000000, 0x00030047, 0x000001C5, 0x00000000, 0x00030047,
    0x000001CA, 0x00000000, 0x00030047, 0x000001CD, 0x00000000, 0x00030047, 0x000001D7, 0x00000000,
    0x00030047, 0x000001D8, 0x00000000, 0x00030047, 0x000001E0, 0x00000000, 0x00030047, 0x000001E4,
    0x00000000, 0x00030047, 0x000001E5, 0x00000000, 0x00030047, 0x000001EC, 0x00000000, 0x00030047,
    0x000001EE, 0x00000000, 0x00030047, 0x000001EF, 0x00000000, 0x00030047, 0x000001F0, 0x00000000,
    0x00030047, 0x000001F1, 0x00000000, 0x00030047, 0x000001F5, 0x00000000, 0x00030047, 0x000001FB,
    0x00000000, 0x00030047, 0x000001FC, 0x00000000, 0x00030047, 0x000001FF, 0x00000000, 0x00030047,
    0x00000202, 0x00000000, 0x00030047, 0x00000206, 0x00000000, 0x00030047, 0x00000209, 0x00000000,
    0x00030047, 0x0000020E, 0x00000000, 0x00030047, 0x00000211, 0x00000000, 0x00030047, 0x0000021C,
    0x00000000, 0x00030047, 0x0000021D, 0x00000000, 0x00030047, 0x00000223, 0x00000000, 0x00030047,
    0x00000227, 0x00000000, 0x00030047, 0x0000022B, 0x00000000, 0x00030047, 0x0000022C, 0x00000000,
    0x00030047, 0x00000233, 0x00000000, 0x00030047, 0x00000235, 0x00000000, 0x00030047, 0x00000236,
    0x00000000, 0x00030047, 0x00000237, 0x00000000, 0x00030047, 0x00000238, 0x00000000, 0x00030047,
    0x0000023C, 0x00000000, 0x00030047, 0x00000242, 0x00000000, 0x00030047, 0x00000243, 0x00000000,
    0x00030047, 0x00000246, 0x00000000, 0x00030047, 0x00000249, 0x00000000, 0x00030047, 0x0000024D,
    0x00000000, 0x00030047, 0x00000250, 0x00000000, 0x00030047, 0x00000255, 0x00000000, 0x00030047,
    0x00000258, 0x00000000, 0x00030047, 0x00000378, 0x00000000, 0x00030047, 0x0000037B, 0x00000000,
    0x00030047, 0x0000037E, 0x00000000, 0x00030047, 0x00000383, 0x00000000, 0x00030047, 0x00000384,
    0x00000000, 0x00030047, 0x00000385, 0x00000000, 0x00030047, 0x000003AA, 0x00000000, 0x00030047,
    0x000003AC, 0x00000000, 0x00030047, 0x000003AD, 0x00000000, 0x00030047, 0x000003BB, 0x00000000,
    0x00030047, 0x000003C3, 0x00000000, 0x00030047, 0x000003C4, 0x00000000, 0x00030047, 0x000003CD,
    0x00000000, 0x00030047, 0x000003CE, 0x00000000, 0x00030047, 0x000003D8, 0x00000000, 0x00030047,
    0x000003DC, 0x00000000, 0x00030047, 0x000003E0, 0x00000000, 0x00030047, 0x000003E4, 0x00000000,
    0x00030047, 0x000003E8, 0x00000000, 0x00030047, 0x000003EB, 0x00000000, 0x00030047, 0x000003EE,
    0x00000000, 0x00030047, 0x000003F8, 0x00000000, 0x00030047, 0x0000040A, 0x00000000, 0x00030047,
    0x00000411, 0x00000000, 0x00030047, 0x00000419, 0x00000000, 0x00030047, 0x0000041A, 0x00000000,
    0x00030047, 0x0000041B, 0x00000000, 0x00030047, 0x0000041F, 0x00000000, 0x00030047, 0x00000424,
    0x00000000, 0x00030047, 0x00000449, 0x00000000, 0x00030047, 0x0000044F, 0x00000000, 0x00030047,
    0x00000456, 0x00000000, 0x00040047, 0x00000456, 0x0000001E, 0x00000000, 0x00030047, 0x00000459,
    0x00000000, 0x00030047, 0x0000045A, 0x00000000, 0x00030047, 0x0000045B, 0x00000000, 0x00030047,
    0x0000045C, 0x00000000, 0x00030047, 0x0000045D, 0x00000000, 0x00030047, 0x00000464, 0x00000000,
    0x00030047, 0x00000467, 0x00000000, 0x00030047, 0x0000046B, 0x00000000, 0x00030047, 0x0000046E,
    0x00000000, 0x00030047, 0x00000475, 0x00000000, 0x00030047, 0x00000478, 0x00000000, 0x00030047,
    0x0000047C, 0x00000000, 0x00030047, 0x0000047F, 0x00000000, 0x00030047, 0x00000486, 0x00000000,
    0x00030047, 0x00000489, 0x00000000, 0x00030047, 0x0000048D, 0x00000000, 0x00030047, 0x00000490,
    0x00000000, 0x00030047, 0x00000497, 0x00000000, 0x00030047, 0x0000049A, 0x00000000, 0x00030047,
    0x0000049E, 0x00000000, 0x00030047, 0x000004A1, 0x00000000, 0x00030047, 0x000004A8, 0x00000000,
    0x00030047, 0x000004AB, 0x00000000, 0x00030047, 0x000004AF, 0x00000000, 0x00030047, 0x000004B2,
    0x00000000, 0x00030047, 0x000004DF, 0x00000000, 0x00030047, 0x000004FF, 0x00000000, 0x00030047,
    0x00000501, 0x00000000, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
    0x00000006, 0x00000020, 0x0004002B, 0x00000006, 0x0000000E, 0x3F800000, 0x0004002B, 0x00000006,
    0x00000015, 0x3F400000, 0x00040017, 0x00000020, 0x00000006, 0x00000004, 0x00040015, 0x00000021,
    0x00000020, 0x00000000, 0x0004002B, 0x00000021, 0x00000022, 0x00000004, 0x0004001C, 0x00000023,
    0x00000020, 0x00000022, 0x00040017, 0x00000024, 0x00000006, 0x00000002, 0x0015001E, 0x00000025,
    0x00000023, 0x00000024, 0x00000024, 0x00000024, 0x00000024, 0x00000024, 0x00000024, 0x00000024,
    0x00000024, 0x00000024, 0x00000024, 0x00000006, 0x00000006, 0x00000006, 0x00000006, 0x00000006,
    0x00000006, 0x00000006, 0x00000006, 0x00040020, 0x00000026, 0x00000002, 0x00000025, 0x0004003B,
    0x00000026, 0x00000027, 0x00000002, 0x00040015, 0x00000028, 0x00000020, 0x00000001, 0x0004002B,
    0x00000028, 0x00000029, 0x00000006, 0x0004002B, 0x00000021, 0x0000002A, 0x00000000, 0x00040020,
    0x0000002B, 0x00000002, 0x00000006, 0x0004002B, 0x00000021, 0x0000002F, 0x00000001, 0x00040020,
    0x00000034, 0x00000001, 0x00000020, 0x0004003B, 0x00000034, 0x00000035, 0x00000001, 0x0004002B,
    0x00000028, 0x00000038, 0x00000004, 0x00040020, 0x00000039, 0x00000002, 0x00000024, 0x00090019,
    0x0000003E, 0x00000006, 0x00000001, 0x00000000, 0x00000000, 0x00000000, 0x00000001, 0x00000000,
    0x00040020, 0x0000003F, 0x00000000, 0x0000003E, 0x0004003B, 0x0000003F, 0x00000040, 0x00000000,
    0x0002001A, 0x00000042, 0x00040020, 0x00000043, 0x00000000, 0x00000042, 0x0004003B, 0x00000043,
    0x00000044, 0x00000000, 0x0003001B, 0x00000046, 0x0000003E, 0x0004002B, 0x00000006, 0x00000049,
    0x00000000, 0x0004002B, 0x00000006, 0x0000004D, 0x3C23D70A, 0x00020014, 0x0000004E, 0x0004002B,
    0x00000006, 0x00000053, 0x3F000000, 0x0005002C, 0x00000024, 0x00000058, 0x00000049, 0x00000049,
    0x0004002B, 0x00000028, 0x0000005A, 0x00000005, 0x00040017, 0x0000005E, 0x00000028, 0x00000002,
    0x0004002B, 0x00000028, 0x00000061, 0x00000001, 0x0005002C, 0x0000005E, 0x00000065, 0x00000061,
    0x00000061, 0x0004002B, 0x00000028, 0x0000006C, 0x00000003, 0x00040017, 0x00000083, 0x00000006,
    0x00000003, 0x0004002B, 0x00000006, 0x00000090, 0xBF000000, 0x0004003B, 0x0000003F, 0x000000A6,
    0x00000000, 0x00040017, 0x000000B0, 0x0000004E, 0x00000003, 0x0004002B, 0x00000006, 0x000000C1,
    0x3E99999A, 0x0004002B, 0x00000006, 0x000000C7, 0x3E800000, 0x0004002B, 0x00000028, 0x000000D1,
    0x00000002, 0x0004002B, 0x00000006, 0x000000D7, 0xC0000000, 0x0004002B, 0x00000006, 0x000000D8,
    0xC0400000, 0x0004002B, 0x00000006, 0x000000DA, 0x3CA3D70A, 0x0006002C, 0x00000083, 0x000000DF,
    0x00000049, 0x00000049, 0x00000049, 0x0005002C, 0x00000024, 0x000000E5, 0x00000053, 0x00000053,
    0x0004003B, 0x0000003F, 0x000000F7, 0x00000000, 0x0004002B, 0x00000028, 0x000000FC, 0x00000000,
    0x0005002C, 0x0000005E, 0x000000FD, 0x000000FC, 0x00000061, 0x0005002C, 0x0000005E, 0x000000FF,
    0x000000FC, 0x000000FC, 0x0005002C, 0x00000024, 0x00000109, 0x00000049, 0x0000000E, 0x0005002C,
    0x0000005E, 0x00000143, 0x00000061, 0x000000FC, 0x0005002C, 0x00000024, 0x0000014E, 0x0000000E,
    0x00000049, 0x0004002B, 0x00000028, 0x0000018A, 0xFFFFFFFF, 0x0005002C, 0x0000005E, 0x0000018B,
    0x0000018A, 0x000000FC, 0x0004002B, 0x00000006, 0x00000196, 0xBF800000, 0x0005002C, 0x00000024,
    0x00000197, 0x00000196, 0x00000049, 0x0005002C, 0x0000005E, 0x00000217, 0x000000FC, 0x0000018A,
    0x0005002C, 0x00000024, 0x00000222, 0x00000049, 0x00000196, 0x0004002B, 0x00000006, 0x0000038B,
    0x358637BD, 0x0004002B, 0x00000006, 0x00000390, 0x3E4CCCCD, 0x0004002B, 0x00000006, 0x000003A1,
    0x3F19999A, 0x0004002B, 0x00000006, 0x000003A8, 0x3D99999A, 0x0006002C, 0x00000083, 0x000003A9,
    0x000003A8, 0x000003A8, 0x000003A8, 0x0004002B, 0x00000006, 0x000003B6, 0x3EAAAAAB, 0x0004002B,
    0x00000006, 0x000003C0, 0x41200000, 0x0004002B, 0x00000006, 0x000003CC, 0x3D4CCCCD, 0x0004002B,
    0x00000028, 0x000003FA, 0x0000000C, 0x0004002B, 0x00000006, 0x0000041E, 0x3DCCCCCD, 0x0004002B,
    0x00000006, 0x00000426, 0x33FFFAE5, 0x0004002B, 0x00000028, 0x00000431, 0x0000000D, 0x00040020,
    0x00000455, 0x00000003, 0x00000020, 0x0004003B, 0x00000455, 0x00000456, 0x00000003, 0x0006002C,
    0x00000083, 0x00000458, 0x0000000E, 0x0000000E, 0x0000000E, 0x0003002E, 0x00000083, 0x000004F9,
    0x0004002B, 0x00000006, 0x000004FE, 0x40555556, 0x00050036, 0x00000002, 0x00000004, 0x00000000,
    0x00000003, 0x000200F8, 0x00000005, 0x00060041, 0x0000002B, 0x0000002C, 0x00000027, 0x00000029,
    0x0000002A, 0x0004003D, 0x00000006, 0x0000002D, 0x0000002C, 0x00060041, 0x0000002B, 0x00000030,
    0x00000027, 0x00000029, 0x0000002F, 0x0004003D, 0x00000006, 0x00000031, 0x00000030, 0x0004003D,
    0x00000020, 0x00000036, 0x00000035, 0x0007004F, 0x00000024, 0x00000037, 0x00000036, 0x00000036,
    0x00000000, 0x00000001, 0x00050041, 0x00000039, 0x0000003A, 0x00000027, 0x00000038, 0x0004003D,
    0x00000024, 0x0000003B, 0x0000003A, 0x00050085, 0x00000024, 0x0000003C, 0x00000037, 0x0000003B,
    0x0004003D, 0x0000003E, 0x00000041, 0x00000040, 0x0004003D, 0x00000042, 0x00000045, 0x00000044,
    0x00050056, 0x00000046, 0x00000047, 0x00000041, 0x00000045, 0x00070058, 0x00000020, 0x0000004A,
    0x00000047, 0x0000003C, 0x00000002, 0x00000049, 0x00050051, 0x00000006, 0x0000004C, 0x0000004A,
    0x00000003, 0x000500BA, 0x0000004E, 0x0000004F, 0x0000004C, 0x0000004D, 0x000600A9, 0x00000006,
    0x00000050, 0x0000004F, 0x0000000E, 0x00000049, 0x000500BA, 0x0000004E, 0x00000054, 0x00000050,
    0x00000053, 0x000300F7, 0x00000057, 0x00000000, 0x000400FA, 0x00000054, 0x00000056, 0x00000059,
    0x000200F8, 0x00000059, 0x00050041, 0x00000039, 0x0000005B, 0x00000027, 0x0000005A, 0x0004003D,
    0x00000024, 0x0000005C, 0x0000005B, 0x000200F9, 0x00000057, 0x000200F8, 0x00000056, 0x000200F9,
    0x00000057, 0x000200F8, 0x00000057, 0x000700F5, 0x00000024, 0x000004D5, 0x0000005C, 0x00000059,
    0x00000058, 0x00000056, 0x00050041, 0x00000039, 0x00000062, 0x00000027, 0x00000061, 0x0004003D,
    0x00000024, 0x00000063, 0x00000062, 0x0004006E, 0x0000005E, 0x00000064, 0x00000063, 0x00050082,
    0x0000005E, 0x00000066, 0x00000064, 0x00000065, 0x00050051, 0x00000006, 0x00000069, 0x0000003C,
    0x00000000, 0x00050051, 0x00000006, 0x0000006B, 0x000004D5, 0x00000000, 0x00060041, 0x0000002B,
    0x0000006D, 0x00000027, 0x0000006C, 0x0000002A, 0x0004003D, 0x00000006, 0x0000006E, 0x0000006D,
    0x0008000C, 0x00000006, 0x00000070, 0x00000001, 0x00000032, 0x0000006B, 0x0000006E, 0x00000069,
    0x0008000C, 0x00000006, 0x00000071, 0x00000001, 0x0000002B, 0x00000070, 0x00000049, 0x0000000E,
    0x00050051, 0x00000006, 0x00000074, 0x0000003C, 0x00000001, 0x00050051, 0x00000006, 0x00000076,
    0x000004D5, 0x00000001, 0x00060041, 0x0000002B, 0x00000077, 0x00000027, 0x0000006C, 0x0000002F,
    0x0004003D, 0x00000006, 0x00000078, 0x00000077, 0x0008000C, 0x00000006, 0x0000007A, 0x00000001,
    0x00000032, 0x00000076, 0x00000078, 0x00000074, 0x0008000C, 0x00000006, 0x0000007B, 0x00000001,
    0x0000002B, 0x0000007A, 0x00000049, 0x0000000E, 0x00050050, 0x00000024, 0x000004F8, 0x00000071,
    0x0000007B, 0x00050085, 0x00000024, 0x00000081, 0x000004F8, 0x00000063, 0x0004006E, 0x0000005E,
    0x00000082, 0x00000081, 0x00050056, 0x00000046, 0x00000088, 0x00000041, 0x00000045, 0x00070058,
    0x00000020, 0x0000008A, 0x00000088, 0x000004F8, 0x00000002, 0x00000049, 0x0007004F, 0x00000024,
    0x0000008E, 0x0000008A, 0x000004F9, 0x00000000, 0x00000001, 0x00050051, 0x00000006, 0x00000092,
    0x0000008A, 0x00000000, 0x0008000C, 0x00000006, 0x00000096, 0x00000001, 0x00000032, 0x00000090,
    0x00000092, 0x00000069, 0x0008000C, 0x00000006, 0x00000097, 0x00000001, 0x0000002B, 0x00000096,
    0x00000049, 0x0000000E, 0x00050051, 0x00000006, 0x0000009A, 0x0000008A, 0x00000001, 0x0008000C,
    0x00000006, 0x0000009E, 0x00000001, 0x00000032, 0x00000053, 0x0000009A, 0x00000074, 0x0008000C,
    0x00000006, 0x0000009F, 0x00000001, 0x0000002B, 0x0000009E, 0x00000049, 0x0000000E, 0x00050050,
    0x00000024, 0x000004FA, 0x00000097, 0x0000009F, 0x00050051, 0x00000006, 0x000000A4, 0x0000008A,
    0x00000002, 0x0004003D, 0x0000003E, 0x000000A7, 0x000000A6, 0x00050056, 0x00000046, 0x000000A9,
    0x000000A7, 0x00000045, 0x00070058, 0x00000020, 0x000000AB, 0x000000A9, 0x000004FA, 0x00000002,
    0x00000049, 0x0008004F, 0x00000083, 0x000000AC, 0x000000AB, 0x000000AB, 0x00000000, 0x00000001,
    0x00000002, 0x0004009C, 0x000000B0, 0x000000B1, 0x000000AC, 0x0004009A, 0x0000004E, 0x000000B2,
    0x000000B1, 0x000400A8, 0x0000004E, 0x000000B3, 0x000000B2, 0x000300F7, 0x000000B5, 0x00000000,
    0x000400FA, 0x000000B3, 0x000000B4, 0x000000B5, 0x000200F8, 0x000000B4, 0x0004009D, 0x000000B0,
    0x000000B7, 0x000000AC, 0x0004009A, 0x0000004E, 0x000000B8, 0x000000B7, 0x000200F9, 0x000000B5,
    0x000200F8, 0x000000B5, 0x000700F5, 0x0000004E, 0x000000B9, 0x000000B2, 0x00000057, 0x000000B8,
    0x000000B4, 0x0008000C, 0x00000006, 0x000000C4, 0x00000001, 0x00000032, 0x000000C1, 0x0000002D,
    0x000000C1, 0x0007000C, 0x00000006, 0x000000C5, 0x00000001, 0x00000028, 0x0000000E, 0x000000C4,
    0x00050085, 0x00000006, 0x000000C9, 0x000000C7, 0x000000A4, 0x0008000C, 0x00000006, 0x000000CE,
    0x00000001, 0x0000002E, 0x0000002D, 0x000000C5, 0x000000C9, 0x00050041, 0x00000039, 0x000000D2,
    0x00000027, 0x000000D1, 0x0004003D, 0x00000024, 0x000000D3, 0x000000D2, 0x00050085, 0x00000024,
    0x000000D4, 0x0000008E, 0x000000D3, 0x0006000C, 0x00000006, 0x000000D5, 0x00000001, 0x00000042,
    0x000000D4, 0x00050085, 0x00000006, 0x000000DB, 0x000000D5, 0x000000DA, 0x0008000C, 0x00000006,
    0x000000DC, 0x00000001, 0x0000002B, 0x000000DB, 0x00000049, 0x0000000E, 0x0008000C, 0x00000006,
    0x000000DD, 0x00000001, 0x0000002E, 0x000000D7, 0x000000D8, 0x000000DC, 0x0004006F, 0x00000024,
    0x000000E4, 0x00000082, 0x00050081, 0x00000024, 0x000000E6, 0x000000E4, 0x000000E5, 0x00050083,
    0x00000024, 0x000000E8, 0x000000E6, 0x000004D5, 0x00050085, 0x00000006, 0x000000EA, 0x000000CE,
    0x00000053, 0x00050085, 0x00000006, 0x000000EE, 0x000000EA, 0x000000EA, 0x0004007F, 0x00000024,
    0x000004FB, 0x0000003C, 0x0008000C, 0x00000024, 0x000000F5, 0x00000001, 0x00000032, 0x000004FB,
    0x00000063, 0x000000E8, 0x0004003D, 0x0000003E, 0x000000F8, 0x000000F7, 0x00050056, 0x00000046,
    0x000000FA, 0x000000F8, 0x00000045, 0x00050080, 0x0000005E, 0x000000FE, 0x00000082, 0x000000FD,
    0x0008000C, 0x0000005E, 0x00000101, 0x00000001, 0x0000002D, 0x000000FE, 0x000000FF, 0x00000066,
    0x00040064, 0x0000003E, 0x00000102, 0x000000FA, 0x0007005F, 0x00000020, 0x00000103, 0x00000102,
    0x00000101, 0x00000002, 0x000000FC, 0x0008004F, 0x00000083, 0x00000104, 0x00000103, 0x00000103,
    0x00000000, 0x00000001, 0x00000002, 0x00050081, 0x00000024, 0x0000010A, 0x000000F5, 0x00000109,
    0x00050094, 0x00000006, 0x0000010E, 0x0000010A, 0x0000010A, 0x00050085, 0x00000006, 0x00000112,
    0x0000010E, 0x000000EE, 0x0008000C, 0x00000006, 0x00000113, 0x00000001, 0x0000002B, 0x00000112,
    0x00000049, 0x0000000E, 0x00050083, 0x00000006, 0x00000464, 0x00000113, 0x0000000E, 0x00050085,
    0x00000006, 0x00000467, 0x00000464, 0x00000464, 0x0008000C, 0x00000006, 0x0000046B, 0x00000001,
    0x00000032, 0x00000015, 0x00000464, 0x00000467, 0x00050085, 0x00000006, 0x0000046E, 0x0000046B,
    0x00000467, 0x0005008E, 0x00000083, 0x0000011A, 0x00000104, 0x0000046E, 0x00050051, 0x00000006,
    0x0000011C, 0x0000011A, 0x00000000, 0x00050051, 0x00000006, 0x0000011D, 0x0000011A, 0x00000001,
    0x00050051, 0x00000006, 0x0000011E, 0x0000011A, 0x00000002, 0x00070050, 0x00000020, 0x0000011F,
    0x0000011C, 0x0000011D, 0x0000011E, 0x0000046E, 0x0006000C, 0x00000006, 0x00000123, 0x00000001,
    0x00000004, 0x0000046E, 0x00050085, 0x00000006, 0x00000129, 0x0000010E, 0x000000DD, 0x0006000C,
    0x00000006, 0x0000012A, 0x00000001, 0x0000001B, 0x00000129, 0x0005008E, 0x00000083, 0x00000132,
    0x00000104, 0x0000012A, 0x00050056, 0x00000046, 0x00000141, 0x000000F8, 0x00000045, 0x00050080,
    0x0000005E, 0x00000144, 0x00000082, 0x00000143, 0x0008000C, 0x0000005E, 0x00000146, 0x00000001,
    0x0000002D, 0x00000144, 0x000000FF, 0x00000066, 0x00040064, 0x0000003E, 0x00000147, 0x00000141,
    0x0007005F, 0x00000020, 0x00000148, 0x00000147, 0x00000146, 0x00000002, 0x000000FC, 0x0008004F,
    0x00000083, 0x00000149, 0x00000148, 0x00000148, 0x00000000, 0x00000001, 0x00000002, 0x00050081,
    0x00000024, 0x0000014F, 0x000000F5, 0x0000014E, 0x00050094, 0x00000006, 0x00000153, 0x0000014F,
    0x0000014F, 0x00050085, 0x00000006, 0x00000157, 0x00000153, 0x000000EE, 0x0008000C, 0x00000006,
    0x00000158, 0x00000001, 0x0000002B, 0x00000157, 0x00000049, 0x0000000E, 0x00050083, 0x00000006,
    0x00000475, 0x00000158, 0x0000000E, 0x00050085, 0x00000006, 0x00000478, 0x00000475, 0x00000475,
    0x0008000C, 0x00000006, 0x0000047C, 0x00000001, 0x00000032, 0x00000015, 0x00000475, 0x00000478,
    0x00050085, 0x00000006, 0x0000047F, 0x0000047C, 0x00000478, 0x0005008E, 0x00000083, 0x0000015F,
    0x00000149, 0x0000047F, 0x00050051, 0x00000006, 0x00000161, 0x0000015F, 0x00000000, 0x00050051,
    0x00000006, 0x00000162, 0x0000015F, 0x00000001, 0x00050051, 0x00000006, 0x00000163, 0x0000015F,
    0x00000002, 0x00070050, 0x00000020, 0x00000164, 0x00000161, 0x00000162, 0x00000163, 0x0000047F,
    0x00050081, 0x00000020, 0x00000166, 0x0000011F, 0x00000164, 0x0006000C, 0x00000006, 0x00000168,
    0x00000001, 0x00000004, 0x0000047F, 0x00050081, 0x00000006, 0x0000016A, 0x00000123, 0x00000168,
    0x00050085, 0x00000006, 0x0000016E, 0x00000153, 0x000000DD, 0x0006000C, 0x00000006, 0x0000016F,
    0x00000001, 0x0000001B, 0x0000016E, 0x0007000C, 0x00000083, 0x00000172, 0x00000001, 0x00000025,
    0x00000104, 0x00000149, 0x0007000C, 0x00000083, 0x00000175, 0x00000001, 0x00000028, 0x00000104,
    0x00000149, 0x0005008E, 0x00000083, 0x00000179, 0x00000149, 0x0000016F, 0x00050081, 0x00000083,
    0x0000017C, 0x00000132, 0x00000179, 0x00050085, 0x00000083, 0x0000017F, 0x00000149, 0x00000179,
    0x0008000C, 0x00000083, 0x00000181, 0x00000001, 0x00000032, 0x00000104, 0x00000132, 0x0000017F,
    0x00050081, 0x00000006, 0x00000184, 0x0000012A, 0x0000016F, 0x00050056, 0x00000046, 0x00000188,
    0x000000F8, 0x00000045, 0x00050080, 0x0000005E, 0x0000018C, 0x00000082, 0x0000018B, 0x0008000C,
    0x0000005E, 0x0000018E, 0x00000001, 0x0000002D, 0x0000018C, 0x000000FF, 0x00000066, 0x00040064,
    0x0000003E, 0x0000018F, 0x00000188, 0x0007005F, 0x00000020, 0x00000190, 0x0000018F, 0x0000018E,
    0x00000002, 0x000000FC, 0x0008004F, 0x00000083, 0x00000191, 0x00000190, 0x00000190, 0x00000000,
    0x00000001, 0x00000002, 0x00050081, 0x00000024, 0x00000198, 0x000000F5, 0x00000197, 0x00050094,
    0x00000006, 0x0000019C, 0x00000198, 0x00000198, 0x00050085, 0x00000006, 0x000001A0, 0x0000019C,
    0x000000EE, 0x0008000C, 0x00000006, 0x000001A1, 0x00000001, 0x0000002B, 0x000001A0, 0x00000049,
    0x0000000E, 0x00050083, 0x00000006, 0x00000486, 0x000001A1, 0x0000000E, 0x00050085, 0x00000006,
    0x00000489, 0x00000486, 0x00000486, 0x0008000C, 0x00000006, 0x0000048D, 0x00000001, 0x00000032,
    0x00000015, 0x00000486, 0x00000489, 0x00050085, 0x00000006, 0x00000490, 0x0000048D, 0x00000489,
    0x0005008E, 0x00000083, 0x000001A8, 0x00000191, 0x00000490, 0x00050051, 0x00000006, 0x000001AA,
    0x000001A8, 0x00000000, 0x00050051, 0x00000006, 0x000001AB, 0x000001A8, 0x00000001, 0x00050051,
    0x00000006, 0x000001AC, 0x000001A8, 0x00000002, 0x00070050, 0x00000020, 0x000001AD, 0x000001AA,
    0x000001AB, 0x000001AC, 0x00000490, 0x00050081, 0x00000020, 0x000001AF, 0x00000166, 0x000001AD,
    0x0006000C, 0x00000006, 0x000001B1, 0x00000001, 0x00000004, 0x00000490, 0x00050081, 0x00000006,
    0x000001B3, 0x0000016A, 0x000001B1, 0x00050085, 0x00000006, 0x000001B7, 0x0000019C, 0x000000DD,
    0x0006000C, 0x00000006, 0x000001B8, 0x00000001, 0x0000001B, 0x000001B7, 0x0007000C, 0x00000083,
    0x000001BB, 0x00000001, 0x00000025, 0x00000172, 0x00000191, 0x0007000C, 0x00000083, 0x000001BE,
    0x00000001, 0x00000028, 0x00000175, 0x00000191, 0x0005008E, 0x00000083, 0x000001C2, 0x00000191,
    0x000001B8, 0x00050081, 0x00000083, 0x000001C5, 0x0000017C, 0x000001C2, 0x0008000C, 0x00000083,
    0x000001CA, 0x00000001, 0x00000032, 0x00000191, 0x000001C2, 0x00000181, 0x00050081, 0x00000006,
    0x000001CD, 0x00000184, 0x000001B8, 0x00050056, 0x00000046, 0x000001D1, 0x000000F8, 0x00000045,
    0x0008000C, 0x0000005E, 0x000001D5, 0x00000001, 0x0000002D, 0x00000082, 0x000000FF, 0x00000066,
    0x00040064, 0x0000003E, 0x000001D6, 0x000001D1, 0x0007005F, 0x00000020, 0x000001D7, 0x000001D6,
    0x000001D5, 0x00000002, 0x000000FC, 0x0008004F, 0x00000083, 0x000001D8, 0x000001D7, 0x000001D7,
    0x00000000, 0x00000001, 0x00000002, 0x00050094, 0x00000006, 0x000001E0, 0x000000F5, 0x000000F5,
    0x00050085, 0x00000006, 0x000001E4, 0x000001E0, 0x000000EE, 0x0008000C, 0x00000006, 0x000001E5,
    0x00000001, 0x0000002B, 0x000001E4, 0x00000049, 0x0000000E, 0x00050083, 0x00000006, 0x00000497,
    0x000001E5, 0x0000000E, 0x00050085, 0x00000006, 0x0000049A, 0x00000497, 0x00000497, 0x0008000C,
    0x00000006, 0x0000049E, 0x00000001, 0x00000032, 0x00000015, 0x00000497, 0x0000049A, 0x00050085,
    0x00000006, 0x000004A1, 0x0000049E, 0x0000049A, 0x0005008E, 0x00000083, 0x000001EC, 0x000001D8,
    0x000004A1, 0x00050051, 0x00000006, 0x000001EE, 0x000001EC, 0x00000000, 0x00050051, 0x00000006,
    0x000001EF, 0x000001EC, 0x00000001, 0x00050051, 0x00000006, 0x000001F0, 0x000001EC, 0x00000002,
    0x00070050, 0x00000020, 0x000001F1, 0x000001EE, 0x000001EF, 0x000001F0, 0x000004A1, 0x00050081,
    0x00000020, 0x000001F3, 0x000001AF, 0x000001F1, 0x0006000C, 0x00000006, 0x000001F5, 0x00000001,
    0x00000004, 0x000004A1, 0x00050081, 0x00000006, 0x000001F7, 0x000001B3, 0x000001F5, 0x00050085,
    0x00000006, 0x000001FB, 0x000001E0, 0x000000DD, 0x0006000C, 0x00000006, 0x000001FC, 0x00000001,
    0x0000001B, 0x000001FB, 0x0007000C, 0x00000083, 0x000001FF, 0x00000001, 0x00000025, 0x000001BB,
    0x000001D8, 0x0007000C, 0x00000083, 0x00000202, 0x00000001, 0x00000028, 0x000001BE, 0x000001D8,
    0x0005008E, 0x00000083, 0x00000206, 0x000001D8, 0x000001FC, 0x00050081, 0x00000083, 0x00000209,
    0x000001C5, 0x00000206, 0x0008000C, 0x00000083, 0x0000020E, 0x00000001, 0x00000032, 0x000001D8,
    0x00000206, 0x000001CA, 0x00050081, 0x00000006, 0x00000211, 0x000001CD, 0x000001FC, 0x00050056,
    0x00000046, 0x00000215, 0x000000F8, 0x00000045, 0x00050080, 0x0000005E, 0x00000218, 0x00000082,
    0x00000217, 0x0008000C, 0x0000005E, 0x0000021A, 0x00000001, 0x0000002D, 0x00000218, 0x000000FF,
    0x00000066, 0x00040064, 0x0000003E, 0x0000021B, 0x00000215, 0x0007005F, 0x00000020, 0x0000021C,
    0x0000021B, 0x0000021A, 0x00000002, 0x000000FC, 0x0008004F, 0x00000083, 0x0000021D, 0x0000021C,
    0x0000021C, 0x00000000, 0x00000001, 0x00000002, 0x00050081, 0x00000024, 0x00000223, 0x000000F5,
    0x00000222, 0x00050094, 0x00000006, 0x00000227, 0x00000223, 0x00000223, 0x00050085, 0x00000006,
    0x0000022B, 0x00000227, 0x000000EE, 0x0008000C, 0x00000006, 0x0000022C, 0x00000001, 0x0000002B,
    0x0000022B, 0x00000049, 0x0000000E, 0x00050083, 0x00000006, 0x000004A8, 0x0000022C, 0x0000000E,
    0x00050085, 0x00000006, 0x000004AB, 0x000004A8, 0x000004A8, 0x0008000C, 0x00000006, 0x000004AF,
    0x00000001, 0x00000032, 0x00000015, 0x000004A8, 0x000004AB, 0x00050085, 0x00000006, 0x000004B2,
    0x000004AF, 0x000004AB, 0x0005008E, 0x00000083, 0x00000233, 0x0000021D, 0x000004B2, 0x00050051,
    0x00000006, 0x00000235, 0x00000233, 0x00000000, 0x00050051, 0x00000006, 0x00000236, 0x00000233,
    0x00000001, 0x00050051, 0x00000006, 0x00000237, 0x00000233, 0x00000002, 0x00070050, 0x00000020,
    0x00000238, 0x00000235, 0x00000236, 0x00000237, 0x000004B2, 0x00050081, 0x00000020, 0x0000023A,
    0x000001F3, 0x00000238, 0x0006000C, 0x00000006, 0x0000023C, 0x00000001, 0x00000004, 0x000004B2,
    0x00050081, 0x00000006, 0x0000023E, 0x000001F7, 0x0000023C, 0x00050085, 0x00000006, 0x00000242,
    0x00000227, 0x000000DD, 0x0006000C, 0x00000006, 0x00000243, 0x00000001, 0x0000001B, 0x00000242,
    0x0007000C, 0x00000083, 0x00000246, 0x00000001, 0x00000025, 0x000001FF, 0x0000021D, 0x0007000C,
    0x00000083, 0x00000249, 0x00000001, 0x00000028, 0x00000202, 0x0000021D, 0x0005008E, 0x00000083,
    0x0000024D, 0x0000021D, 0x00000243, 0x00050081, 0x00000083, 0x00000250, 0x00000209, 0x0000024D,
    0x0008000C, 0x00000083, 0x00000255, 0x00000001, 0x00000032, 0x0000021D, 0x0000024D, 0x0000020E,
    0x00050081, 0x00000006, 0x00000258, 0x00000211, 0x00000243, 0x00050088, 0x00000006, 0x00000378,
    0x0000000E, 0x00000258, 0x0005008E, 0x00000083, 0x0000037B, 0x00000250, 0x00000378, 0x0005008E,
    0x00000083, 0x0000037E, 0x00000255, 0x00000378, 0x0004007F, 0x00000083, 0x000004FC, 0x0000037B,
    0x0008000C, 0x00000083, 0x00000383, 0x00000001, 0x00000032, 0x000004FC, 0x0000037B, 0x0000037E,
    0x0006000C, 0x00000083, 0x00000384, 0x00000001, 0x00000004, 0x00000383, 0x0006000C, 0x00000083,
    0x00000385, 0x00000001, 0x0000001F, 0x00000384, 0x00050051, 0x00000006, 0x00000388, 0x0000023A,
    0x00000003, 0x0006000C, 0x00000006, 0x00000389, 0x00000001, 0x00000004, 0x00000388, 0x0007000C,
    0x00000006, 0x0000038C, 0x00000001, 0x00000028, 0x0000023E, 0x0000038B, 0x00050088, 0x00000006,
    0x0000038D, 0x00000389, 0x0000038C, 0x000500BA, 0x0000004E, 0x00000391, 0x0000038D, 0x00000390,
    0x000300F7, 0x00000394, 0x00000000, 0x000400FA, 0x00000391, 0x00000393, 0x0000039B, 0x000200F8,
    0x0000039B, 0x000200F9, 0x00000394, 0x000200F8, 0x00000393, 0x0008004F, 0x00000083, 0x00000396,
    0x0000023A, 0x0000023A, 0x00000000, 0x00000001, 0x00000002, 0x00060050, 0x00000083, 0x00000399,
    0x00000388, 0x00000388, 0x00000388, 0x00050088, 0x00000083, 0x0000039A, 0x00000396, 0x00000399,
    0x000200F9, 0x00000394, 0x000200F8, 0x00000394, 0x000700F5, 0x00000083, 0x000004D9, 0x0000037B,
    0x0000039B, 0x0000039A, 0x00000393, 0x0008000C, 0x00000006, 0x000003A3, 0x00000001, 0x00000031,
    0x00000390, 0x000003A1, 0x0000038D, 0x00060050, 0x00000083, 0x000003A4, 0x000003A3, 0x000003A3,
    0x000003A3, 0x0008000C, 0x00000083, 0x000003A5, 0x00000001, 0x0000002E, 0x0000037B, 0x000004D9,
    0x000003A4, 0x00050083, 0x00000083, 0x000003AA, 0x00000246, 0x000003A9, 0x00050081, 0x00000083,
    0x000003AC, 0x00000249, 0x000003A9, 0x0008000C, 0x00000083, 0x000003AD, 0x00000001, 0x0000002B,
    0x000003A5, 0x000003AA, 0x000003AC, 0x00050051, 0x00000006, 0x000003AF, 0x000003AD, 0x00000000,
    0x00050051, 0x00000006, 0x000003B1, 0x000003AD, 0x00000001, 0x00050051, 0x00000006, 0x000003B3,
    0x000003AD, 0x00000002, 0x00050085, 0x00000006, 0x000003B7, 0x00000388, 0x000003B6, 0x00070050,
    0x00000020, 0x000004FD, 0x000003AF, 0x000003B1, 0x000003B3, 0x000003B7, 0x00050083, 0x00000006,
    0x000003BB, 0x0000000E, 0x000000A4, 0x00050085, 0x00000006, 0x000003C1, 0x00000388, 0x000004FE,
    0x00050085, 0x00000006, 0x000003C3, 0x000003C0, 0x000000D5, 0x0008000C, 0x00000006, 0x000003C4,
    0x00000001, 0x0000002B, 0x000003C3, 0x00000049, 0x0000000E, 0x0008000C, 0x00000006, 0x000003C5,
    0x00000001, 0x0000002E, 0x000003BB, 0x000003C1, 0x000003C4, 0x0007000C, 0x00000006, 0x000003C6,
    0x00000001, 0x00000025, 0x000003BB, 0x000003C5, 0x00050085, 0x00000006, 0x000003CD, 0x000000D5,
    0x000003CC, 0x0008000C, 0x00000006, 0x000003CE, 0x00000001, 0x0000002B, 0x000003CD, 0x00000049,
    0x0000000E, 0x0008000C, 0x00000006, 0x000003CF, 0x00000001, 0x0000002E, 0x000003C6, 0x000003B7,
    0x000003CE, 0x0007000C, 0x00000006, 0x000003D0, 0x00000001, 0x00000025, 0x000003C6, 0x000003CF,
    0x0007000C, 0x00000006, 0x000003D8, 0x00000001, 0x00000028, 0x000000A4, 0x000003CE, 0x0008000C,
    0x00000006, 0x000003DC, 0x00000001, 0x0000002E, 0x00000031, 0x0000000E, 0x000003D8, 0x0005008E,
    0x00000083, 0x000003E0, 0x00000385, 0x000003DC, 0x00050083, 0x00000083, 0x000003E4, 0x0000037B,
    0x000003E0, 0x00050081, 0x00000083, 0x000003E8, 0x0000037B, 0x000003E0, 0x0007000C, 0x00000083,
    0x000003EB, 0x00000001, 0x00000025, 0x00000249, 0x000003E8, 0x0007000C, 0x00000083, 0x000003EE,
    0x00000001, 0x00000028, 0x00000246, 0x000003E4, 0x000300F7, 0x000003F1, 0x00000000, 0x000400FA,
    0x000000B9, 0x000003F0, 0x000003F1, 0x000200F8, 0x000003F0, 0x0008004F, 0x00000083, 0x000003F3,
    0x000004FD, 0x000004FD, 0x00000000, 0x00000001, 0x00000002, 0x000200F9, 0x000003F1, 0x000200F8,
    0x000003F1, 0x000700F5, 0x00000083, 0x000004DF, 0x000000AC, 0x00000394, 0x000003F3, 0x000003F0,
    0x0008000C, 0x00000083, 0x000003F8, 0x00000001, 0x0000002B, 0x000004DF, 0x000003EE, 0x000003EB,
    0x00050041, 0x0000002B, 0x000003FB, 0x00000027, 0x000003FA, 0x0004003D, 0x00000006, 0x000003FC,
    0x000003FB, 0x0006000C, 0x00000006, 0x000003FF, 0x00000001, 0x00000004, 0x00000092, 0x0006000C,
    0x00000006, 0x00000402, 0x00000001, 0x00000004, 0x0000009A, 0x00050081, 0x00000006, 0x00000403,
    0x000003FF, 0x00000402, 0x000500BA, 0x0000004E, 0x00000404, 0x00000403, 0x0000038B, 0x000600A9,
    0x00000006, 0x000004FF, 0x00000404, 0x00000049, 0x000003FC, 0x000500BA, 0x000000B0, 0x0000040A,
    0x000003EE, 0x000004DF, 0x0004009A, 0x0000004E, 0x0000040B, 0x0000040A, 0x000400A8, 0x0000004E,
    0x0000040C, 0x0000040B, 0x000300F7, 0x0000040E, 0x00000000, 0x000400FA, 0x0000040C, 0x0000040D,
    0x0000040E, 0x000200F8, 0x0000040D, 0x000500BA, 0x000000B0, 0x00000411, 0x000004DF, 0x000003EB,
    0x0004009A, 0x0000004E, 0x00000412, 0x00000411, 0x000200F9, 0x0000040E, 0x000200F8, 0x0000040E,
    0x000700F5, 0x0000004E, 0x00000413, 0x0000040B, 0x000003F1, 0x00000412, 0x0000040D, 0x000600A9,
    0x00000006, 0x00000415, 0x00000413, 0x000004FF, 0x0000000E, 0x0008000C, 0x00000006, 0x00000419,
    0x00000001, 0x0000002B, 0x00000415, 0x00000049, 0x0000000E, 0x00060050, 0x00000083, 0x0000041A,
    0x00000419, 0x00000419, 0x00000419, 0x0008000C, 0x00000083, 0x0000041B, 0x00000001, 0x0000002E,
    0x000003F8, 0x000004DF, 0x0000041A, 0x0007000C, 0x00000006, 0x0000041F, 0x00000001, 0x00000025,
    0x000003D0, 0x0000041E, 0x0008000C, 0x00000006, 0x00000424, 0x00000001, 0x0000002E, 0x0000041F,
    0x000003D0, 0x00000419, 0x0008000C, 0x00000006, 0x0000042A, 0x00000001, 0x00000032, 0x00000388,
    0x000003B6, 0x00000424, 0x0007000C, 0x00000006, 0x0000042B, 0x00000001, 0x00000028, 0x00000426,
    0x0000042A, 0x00050088, 0x00000006, 0x00000430, 0x000003B7, 0x0000042B, 0x00050041, 0x0000002B,
    0x00000432, 0x00000027, 0x00000431, 0x0004003D, 0x00000006, 0x00000433, 0x00000432, 0x00050081,
    0x00000006, 0x00000434, 0x00000430, 0x00000433, 0x00050081, 0x00000006, 0x00000436, 0x00000434,
    0x00000050, 0x0008000C, 0x00000006, 0x00000437, 0x00000001, 0x0000002B, 0x00000436, 0x00000049,
    0x0000000E, 0x000500BE, 0x0000004E, 0x0000043A, 0x00000437, 0x0000000E, 0x000300F7, 0x0000043D,
    0x00000000, 0x000400FA, 0x0000043A, 0x0000043C, 0x00000440, 0x000200F8, 0x00000440, 0x0008004F,
    0x00000083, 0x00000443, 0x000004FD, 0x000004FD, 0x00000000, 0x00000001, 0x00000002, 0x00060050,
    0x00000083, 0x00000445, 0x00000437, 0x00000437, 0x00000437, 0x0008000C, 0x00000083, 0x00000446,
    0x00000001, 0x0000002E, 0x0000041B, 0x00000443, 0x00000445, 0x000200F9, 0x0000043D, 0x000200F8,
    0x0000043C, 0x0008004F, 0x00000083, 0x0000043F, 0x000004FD, 0x000004FD, 0x00000000, 0x00000001,
    0x00000002, 0x000200F9, 0x0000043D, 0x000200F8, 0x0000043D, 0x000700F5, 0x00000083, 0x000004F0,
    0x00000446, 0x00000440, 0x0000043F, 0x0000043C, 0x0004009C, 0x000000B0, 0x00000449, 0x000004F0,
    0x0004009A, 0x0000004E, 0x0000044A, 0x00000449, 0x000400A8, 0x0000004E, 0x0000044B, 0x0000044A,
    0x000300F7, 0x0000044D, 0x00000000, 0x000400FA, 0x0000044B, 0x0000044C, 0x0000044D, 0x000200F8,
    0x0000044C, 0x0004009D, 0x000000B0, 0x0000044F, 0x000004F0, 0x0004009A, 0x0000004E, 0x00000450,
    0x0000044F, 0x000200F9, 0x0000044D, 0x000200F8, 0x0000044D, 0x000700F5, 0x0000004E, 0x00000451,
    0x0000044A, 0x0000043D, 0x00000450, 0x0000044C, 0x00060050, 0x000000B0, 0x00000500, 0x00000451,
    0x00000451, 0x00000451, 0x000600A9, 0x00000083, 0x00000501, 0x00000500, 0x0000037B, 0x000004F0,
    0x0008000C, 0x00000083, 0x00000459, 0x00000001, 0x0000002B, 0x00000501, 0x000000DF, 0x00000458,
    0x00050051, 0x00000006, 0x0000045A, 0x00000459, 0x00000000, 0x00050051, 0x00000006, 0x0000045B,
    0x00000459, 0x00000001, 0x00050051, 0x00000006, 0x0000045C, 0x00000459, 0x00000002, 0x00070050,
    0x00000020, 0x0000045D, 0x0000045A, 0x0000045B, 0x0000045C, 0x0000000E, 0x0003003E, 0x00000456,
    0x0000045D, 0x000100FD, 0x00010038,
};
